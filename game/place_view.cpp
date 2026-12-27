#include "place_view.h"

#include "core/log.h"
#include "flight/camera.h"
#include "model_mesh.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/quaternion.hpp>

namespace exo::game {
namespace {

constexpr f64 kPixelError = 1.5;
constexpr f64 kGlow = 60000.0;       // cd/m^2: bright enough to read as a lamp at the game's daylight exposure
constexpr f64 kMoteCeiling = 60.0;   // metres above the ground: above this nothing drifts
constexpr f64 kOutpostRange = 6000.0; // metres: beyond this an outpost is not drawn
constexpr f64 kStationRange = 8000.0;

// Turns a model (+Y up, looking along -Z) to stand upright at `up`, facing `forward`.
dquat facing(const dvec3& forward, const dvec3& up) {
    const dvec3 back = -glm::normalize(forward - up * glm::dot(forward, up));
    const dvec3 right = glm::normalize(glm::cross(up, back));
    return glm::quat_cast(glm::dmat3(right, up, back));
}

} // namespace

dvec3 PlaceView::ground(const dvec3& middle, f64 east, f64 north) const {
    const PlanetSurface& surface = m_planet.surface();
    const TangentFrame here = tangentFrame(middle);
    const dvec3 up = glm::normalize(middle + (here.east * east + here.north * north) / surface.desc().radius);
    return up * (surface.desc().radius + surface.elevation(up, 0.5));
}

Result<const PlaceView::Model*> PlaceView::model(const std::string& assetDirectory, const std::string& name) {
    const auto found = m_models.find(name);
    if (found != m_models.end()) return &found->second;
    Model& out = m_models[name];
    auto file = loadModel(assetDirectory + "/models/" + name + ".emodel");
    if (!file) {
        LOG_WARN("place", "{} is not drawn: {}", name, file.error());
        return &out;
    }
    std::vector<render::MaterialHandle> materials;
    for (const std::string& material : file->materials) {
        auto handle = m_assets.modelMaterial(assetDirectory, material);
        if (!handle) return Error{handle.error()};
        materials.push_back(*handle);
    }
    for (const ModelLod& lod : file->variants.at(0).lods) {
        Level level{lod.error, {}};
        for (const ModelSubmesh& submesh : lod.submeshes) {
            auto mesh = m_assets.mesh(submeshData(lod, submesh));
            if (!mesh) return Error{mesh.error()};
            level.parts.push_back({*mesh, materials.at(submesh.material)});
        }
        out.levels.push_back(std::move(level));
    }
    if (auto colliders = physics::loadColliders(assetDirectory + "/collision/" + name + ".ini"); colliders) {
        if (const auto own = colliders->find(file->variants.at(0).name); own != colliders->end())
            out.collider = std::move(own->second);
    }
    return &out;
}

Result<std::unique_ptr<PlaceView>> PlaceView::create(render::Renderer& renderer, PlanetView& planet,
                                                     const std::string& assetDirectory,
                                                     const std::map<std::string, place::Place>& places,
                                                     const dvec3& start) {
    std::unique_ptr<PlaceView> view(new PlaceView(renderer, planet));
    const auto named = [&](const std::string& name) {
        const auto it = places.find(name);
        return it == places.end() ? place::Place{} : it->second;
    };
    view->m_place = named(planet.living() ? "home" : planet.world());
    // The station hangs over the landing area of the world with a story, as PlayView puts it.
    std::optional<flight::StationSite> station;
    if (!planet.sites().empty())
        station = flight::stationAbove(planet.surface().desc(), planet.sites().front().direction);
    view->m_station = station;
    if (station) view->m_above = named("station");

    auto ball = view->m_assets.mesh(render::makeSphere(1.0f, 4, 6));
    if (!ball) return Error{ball.error()};
    view->m_ball = *ball;
    MaterialDef mote;
    mote.baseColor = view->m_place.motes.colour;
    mote.roughness = 1.0f;
    view->m_mote = view->m_assets.material(mote);
    MaterialDef jet;
    jet.baseColor = vec3(0.0f);
    jet.emissive = vec3(0.35f, 0.65f, 1.0f) * static_cast<f32>(kGlow);
    view->m_jet = view->m_assets.material(jet);
    view->m_drift.create(view->m_place.motes.count, 17);

    for (const place::Place* p : {&view->m_place, &view->m_above})
        for (const place::Traffic& t : p->traffic)
            if (auto m = view->model(assetDirectory, t.model); !m) return Error{m.error()};

    if (view->m_place.outpost)
        for (const dvec3& site : place::outpostSites()) view->m_middles.push_back(site);
    else
        view->m_middles.push_back(glm::normalize(start));

    const auto addLamp = [&](const place::Light& light, const dvec3& position) {
        MaterialDef def;
        def.baseColor = vec3(0.02f);
        view->m_lamps.push_back({light, position, view->m_assets.material(def), false});
    };
    if (view->m_place.outpost) {
        const place::Place& p = view->m_place;
        for (dvec3& site : view->m_middles) {
            // From where a ship that comes down at the site comes to rest, so that the outpost is in view from there.
            site = flight::parkingSpot(planet.surface(), site * planet.surface().desc().radius, 400.0);
            const TangentFrame here = tangentFrame(site);
            const f64 radius = planet.surface().desc().radius;
            const dvec3 middle = glm::normalize(site + (here.east * p.east + here.north * p.north) / radius);
            const TangentFrame frame = tangentFrame(middle);
            f64 reach = 12.0;
            for (const place::Prop& prop : p.props) {
                auto m = view->model(assetDirectory, prop.model);
                if (!m) return Error{m.error()};
                const dvec3 at = view->ground(middle, prop.east, prop.north);
                const dvec3 up = glm::normalize(at);
                const dvec3 forward = frame.north * std::cos(prop.yaw) + frame.east * std::sin(prop.yaw);
                view->m_standing.push_back({*m, at + up * prop.lift, facing(forward, up)});
                reach = std::max(reach, std::hypot(prop.east, prop.north) + 6.0);
            }
            for (const place::Light& light : p.lights) {
                const dvec3 at = view->ground(middle, light.at.x, light.at.y);
                addLamp(light, at + glm::normalize(at) * light.at.z);
            }
            planet.keepClear(view->ground(middle, 0.0, 0.0), reach);
            site = middle;
        }
    }
    if (station)
        for (const place::Light& light : view->m_above.lights)
            addLamp(light, station->position + station->orientation * light.at);
    return view;
}

std::vector<flight::Hull> PlaceView::hulls() const {
    std::vector<flight::Hull> out;
    for (const Standing& s : m_standing)
        if (!s.model->collider.boxes.empty()) out.push_back({&s.model->collider, s.position, s.orientation});
    return out;
}

void PlaceView::draw(render::RenderScene& scene, f64 pixelsPerRadian, const Model& model, const dvec3& position,
                     const dquat& orientation, f64 scale) const {
    if (model.levels.empty()) return;
    const f64 allowed =
        glm::distance(position, scene.camera.position) * kPixelError / (pixelsPerRadian * std::max(scale, 1e-3));
    const Level* chosen = &model.levels.front();
    for (const Level& level : model.levels)
        if (level.error <= allowed) chosen = &level;
    for (const Part& part : chosen->parts) {
        render::MeshInstance i;
        i.mesh = part.mesh;
        i.material = part.material;
        i.position = position;
        i.orientation = quat(orientation);
        i.scale = vec3(static_cast<f32>(scale));
        scene.instances.push_back(i);
    }
}

void PlaceView::render(render::RenderScene& scene, u32 viewportHeight, f64 delta) {
    m_time += delta;
    const dvec3 eye = scene.camera.position;
    const f64 pixelsPerRadian = viewportHeight / (2.0 * std::tan(0.5 * f64{scene.camera.verticalFov}));
    const PlanetDesc& desc = m_planet.surface().desc();

    const dvec3 up = glm::normalize(eye);
    dvec3 middle = m_middles.front();
    for (const dvec3& m : m_middles)
        if (glm::dot(m, up) > glm::dot(middle, up)) middle = m;
    const dvec3 floor = ground(middle, 0.0, 0.0);
    m_outpost = m_place.outpost ? glm::distance(eye, floor) : 1e12;
    m_craft = 1e12;
    m_stationAway = m_station ? glm::distance(eye, m_station->position) : 1e12;

    for (const Standing& s : m_standing)
        if (glm::distance(s.position, eye) < kOutpostRange) draw(scene, pixelsPerRadian, *s.model, s.position, s.orientation, 1.0);

    for (size_t i = 0; i < m_lamps.size(); ++i) {
        Lamp& lamp = m_lamps[i];
        const f64 away = glm::distance(lamp.position, eye);
        if (away > kStationRange) continue;
        const bool on = place::lit(lamp.light, static_cast<u32>(i), m_time);
        if (on != lamp.lit) {
            MaterialDef def;
            def.baseColor = lamp.light.colour * 0.05f;
            def.emissive = on ? lamp.light.colour * static_cast<f32>(kGlow) : vec3(0.0f);
            m_renderer.updateMaterial(lamp.material, def);
            lamp.lit = on;
        }
        render::MeshInstance ball;
        ball.mesh = m_ball;
        ball.material = lamp.material;
        ball.position = lamp.position;
        // Never under a pixel while lit, so that a beacon shows from far off.
        const f64 size = on ? std::max(lamp.light.size, 0.9 * away / pixelsPerRadian) : lamp.light.size;
        ball.scale = vec3(static_cast<f32>(size));
        scene.instances.push_back(ball);
    }

    // Craft, over the world or round the station.
    const auto fly = [&](const place::Place& p, const dvec3& over, const glm::dmat3& axes) {
        u32 number = 0;
        for (const place::Traffic& t : p.traffic) {
            const Model& craft = m_models[t.model];
            for (u32 i = 0; i < t.count; ++i, ++number) {
                const place::Flight f = place::flightAt(t, number, m_time);
                const dvec3 at = over + axes * f.offset;
                const dquat turn = facing(axes * f.heading, axes[2]);
                draw(scene, pixelsPerRadian, craft, at, turn, t.scale);
                m_craft = std::min(m_craft, glm::distance(at, eye));
                if (craft.levels.empty()) continue;
                // Its drive, showing aft as a point of blue light.
                render::MeshInstance jet;
                jet.mesh = m_ball;
                jet.material = m_jet;
                jet.position = at + turn * dvec3(0.0, 0.0, 9.0 * t.scale);
                jet.scale = vec3(static_cast<f32>(
                    std::max(0.35 * t.scale, 0.8 * glm::distance(at, eye) / pixelsPerRadian)));
                scene.instances.push_back(jet);
            }
        }
    };
    const TangentFrame here = tangentFrame(middle);
    fly(m_place, floor, glm::dmat3(here.east, here.north, middle));
    if (m_station && m_stationAway < kStationRange) {
        const glm::dmat3 model = glm::mat3_cast(m_station->orientation);
        fly(m_above, m_station->position, glm::dmat3(model[0], -model[2], model[1]));
    }

    // Motes, near the ground only.
    const f64 height = glm::length(eye) - desc.radius - std::max(m_planet.surface().elevation(up, 8.0),
                                                                desc.hasOcean ? desc.seaLevel : -1e9);
    if (m_drift.count() == 0 || height > kMoteCeiling) return;
    const TangentFrame local = tangentFrame(up);
    const dvec3 wind = m_place.motes.wind;
    m_drift.update(local.east * wind.x + local.north * wind.y + up * wind.z, delta);
    const bool glow = m_place.motes.nightGlow > 0.0 && glm::dot(dvec3(scene.sunDirection), up) < -0.05;
    MaterialDef def;
    def.baseColor = m_place.motes.colour;
    def.roughness = 1.0f;
    def.emissive = m_place.motes.colour * 7000.0f; // air lights a speck from all round: never a black dot on the sky
    if (glow) def.emissive = vec3(0.6f, 1.0f, 0.25f) * static_cast<f32>(kGlow * m_place.motes.nightGlow);
    m_renderer.updateMaterial(m_mote, def);
    // Fireflies are far fewer than seeds.
    const u32 count = glow ? m_drift.count() / 8 : m_drift.count();
    for (u32 i = 0; i < count; ++i) {
        const dvec3 at = m_drift.position(i, eye);
        if (glm::distance(at, eye) < 1.5) continue; // one against the eye would fill the screen
        render::MeshInstance mote;
        mote.mesh = m_ball;
        mote.material = m_mote;
        mote.position = at;
        mote.scale = vec3(static_cast<f32>(m_place.motes.size * (0.6 + 0.8 * std::fmod(i * 0.618, 1.0))));
        scene.instances.push_back(mote);
    }
}

void PlaceView::hear(Heard& heard) const {
    heard.outpost = std::clamp(1.0 - (m_outpost - 20.0) / 130.0, 0.0, 1.0);
    heard.station = std::clamp(1.0 - (m_stationAway - 60.0) / 900.0, 0.0, 1.0);
    heard.passing = std::clamp(1.0 - (m_craft - 40.0) / 500.0, 0.0, 1.0);
}

} // namespace exo::game
