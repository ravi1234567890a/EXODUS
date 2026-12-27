#include "creature_view.h"

#include "assets/model.h"
#include "core/log.h"

#include <glm/gtc/quaternion.hpp>

namespace exo::game {
namespace {

constexpr f64 kDrawRange = 400.0;   // metres; an animal further off is a few pixels
constexpr f64 kPrintRange = 60.0;   // metres
constexpr f64 kPrintLift = 0.04;    // metres above the ground, so that prints do not flicker through it
constexpr u64 kStagEvery = 5;       // one grazer in this many is a stag
// The order of the variants tools/assets/build_creatures.py writes.
constexpr size_t kStand = 0, kWalk = 1, kRun = 7, kEat = 13, kLook = 17, kPoses = 19;

render::MeshData meshData(const ecosystem::Mesh& mesh) {
    render::MeshData out;
    out.indices = mesh.indices;
    for (size_t i = 0; i < mesh.positions.size(); ++i) {
        const vec3 n = mesh.normals[i];
        const vec3 t = glm::normalize(glm::cross(std::abs(n.y) < 0.99f ? vec3(0, 1, 0) : vec3(1, 0, 0), n));
        out.vertices.push_back(
            {mesh.positions[i], render::packOctahedral(n), mesh.uvs[i], render::packTangent(t, false), ~0u});
    }
    return out;
}

quat narrow(const dquat& q) {
    return {static_cast<f32>(q.w), static_cast<f32>(q.x), static_cast<f32>(q.y), static_cast<f32>(q.z)};
}

} // namespace

Result<std::unique_ptr<CreatureView>> CreatureView::create(render::Renderer& renderer, const PlanetSurface& surface,
                                                           const std::string& assetDirectory) {
    auto bestiary = ecosystem::Bestiary::load(assetDirectory + "/ecosystem/earthlike.creatures");
    if (!bestiary) return Error{bestiary.error()};
    std::unique_ptr<CreatureView> view(new CreatureView(renderer));
    view->m_ecosystem = std::make_unique<ecosystem::Ecosystem>(surface, std::move(*bestiary));

    const auto add = [&](const ecosystem::Mesh& mesh, const vec3& color, const vec3& glow) -> Result<Part> {
        auto handle = view->m_assets.mesh(meshData(mesh));
        if (!handle) return Error{handle.error()};
        MaterialDef material;
        material.baseColor = color;
        material.roughness = 0.85f;
        material.emissive = glow;
        return Part{*handle, view->m_assets.material(material)};
    };
    for (size_t plan = 0; plan < view->m_bodies.size(); ++plan)
        for (const ecosystem::BodyPart& part : ecosystem::makeBody(static_cast<ecosystem::BodyPlan>(plan)).parts) {
            auto added = add(part.mesh, part.color, part.glow);
            if (!added) return Error{added.error()};
            view->m_bodies[plan].push_back(*added);
        }
    auto print = add(ecosystem::makeFootprint(), vec3(0.025f, 0.018f, 0.012f), vec3(0.0f));
    if (!print) return Error{print.error()};
    view->m_print = *print;
    view->loadDeer(assetDirectory);
    return view;
}

void CreatureView::loadDeer(const std::string& assetDirectory) {
    const char* const names[] = {"animal_doe", "animal_stag"};
    for (size_t kind = 0; kind < m_deer.size(); ++kind) {
        auto model = loadModel(assetDirectory + "/models/" + names[kind] + ".emodel");
        if (!model || model->variants.size() != kPoses) {
            LOG_WARN("creatures", "{} is drawn as a plain shape: {}", names[kind],
                     model ? "unexpected number of poses" : model.error());
            continue;
        }
        std::vector<render::MaterialHandle> materials;
        for (const std::string& name : model->materials)
            if (auto handle = m_assets.modelMaterial(assetDirectory, name)) materials.push_back(*handle);
        if (materials.size() != model->materials.size()) continue;
        std::vector<Pose> poses;
        for (const ModelVariant& variant : model->variants) {
            Pose pose;
            const ModelLod& lod = variant.lods.front();
            for (const ModelSubmesh& submesh : lod.submeshes) {
                auto mesh = m_assets.mesh(submeshData(lod, submesh));
                if (!mesh) return;
                pose.push_back({*mesh, materials[submesh.material]});
            }
            poses.push_back(std::move(pose));
        }
        m_deer[kind] = std::move(poses);
    }
}

size_t CreatureView::deerPose(const ecosystem::Animal& a, f64 time) {
    using ecosystem::State;
    const bool running = a.state == State::Flee || a.state == State::Charge;
    if (a.speed > 0.01) { // six poses to a stride
        const auto step = static_cast<size_t>(std::fmod(a.stride / 6.283185307179586, 1.0) * 6.0) % 6;
        return (running ? kRun : kWalk) + step;
    }
    const f64 own = time + static_cast<f64>(a.id % 997) * 0.37;
    if (a.state == State::Graze || a.state == State::Sleep) return kEat + static_cast<size_t>(own * 0.6) % 4;
    if (a.state == State::Alert) return kStand;
    return static_cast<size_t>(own * 0.15) % 3 == 0 ? kLook + a.id % 2 : kStand;
}

void CreatureView::update(f64 delta, const ecosystem::Observer& observer, const ecosystem::Sky& sky) {
    m_time += delta;
    m_ecosystem->update(delta, observer, sky);
    (void)m_ecosystem->takeEvents(); // nothing listens yet: sound and damage will
}

void CreatureView::render(render::RenderScene& scene, const dvec3& camera) {
    const auto add = [&](const Part& part, const dvec3& position, const quat& orientation, f32 size) {
        render::MeshInstance instance;
        instance.mesh = part.mesh;
        instance.material = part.material;
        instance.position = position;
        instance.orientation = orientation;
        instance.scale = vec3(size);
        scene.instances.push_back(instance);
    };

    for (const ecosystem::Animal& a : m_ecosystem->animals()) {
        if (a.dug >= 1.0 || glm::distance(a.position, camera) > kDrawRange) continue;
        const ecosystem::Species& species = m_ecosystem->bestiary().species[a.species];
        const auto plan = static_cast<size_t>(species.body);
        const f64 size = species.height * a.scale;
        const dquat stance = ecosystem::stance(a.position, a.heading);
        const size_t kind = a.id % kStagEvery == 0 ? 1 : 0;
        if (species.body == ecosystem::BodyPlan::Grazer && !m_deer[kind].empty()) {
            for (const Part& part : m_deer[kind][deerPose(a, m_time)])
                add(part, a.position, narrow(stance), static_cast<f32>(size));
            continue;
        }
        ecosystem::pose(species.body, a, m_time, m_poses);
        for (size_t i = 0; i < m_poses.size(); ++i)
            add(m_bodies[plan][i], a.position + stance * (dvec3(m_poses[i].position) * size),
                narrow(stance) * m_poses[i].rotation, static_cast<f32>(size));
    }

    m_ecosystem->footprints(camera, kPrintRange, m_prints);
    for (const ecosystem::Footprint& p : m_prints)
        add(m_print, p.position + glm::normalize(p.position) * kPrintLift,
            narrow(ecosystem::stance(p.position, p.heading)), static_cast<f32>(p.size));
}

} // namespace exo::game
