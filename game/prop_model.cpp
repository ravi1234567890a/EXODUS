#include "prop_model.h"

#include "core/log.h"
#include "model_mesh.h"
#include "world/planet.h"

#include <cmath>

namespace exo::game {
namespace {
constexpr f64 kPixelError = 1.5; // largest error on screen of a coarser level of detail
} // namespace

Result<std::unique_ptr<PropModel>> PropModel::create(render::Renderer& renderer, const std::string& assetDirectory,
                                                     const std::string& name, f32 highlight) {
    std::unique_ptr<PropModel> prop(new PropModel(renderer));
    auto model = loadModel(assetDirectory + "/models/" + name + ".emodel");
    if (!model) {
        LOG_WARN("props", "{} is not drawn: {}", name, model.error());
        return prop;
    }
    std::vector<std::pair<render::MaterialHandle, render::MaterialHandle>> materials; // as usual, and lit up
    for (const std::string& material : model->materials) {
        auto plain = prop->m_assets.modelMaterial(assetDirectory, material);
        if (!plain) return Error{plain.error()};
        render::MaterialHandle lit = *plain;
        if (highlight > 0.0f) {
            auto config = Config::load(assetDirectory + "/materials/" + material + ".material");
            if (!config) return Error{config.error()};
            auto definition = MaterialDef::fromConfig(*config);
            if (!definition) return Error{material + ": " + definition.error()};
            definition->emissive += vec3(highlight);
            lit = prop->m_assets.adopt(renderer.addStreamedMaterial(*definition));
        }
        materials.emplace_back(*plain, lit);
    }
    for (const ModelVariant& variant : model->variants) {
        std::vector<Level>& levels = prop->m_variants[variant.name];
        for (const ModelLod& lod : variant.lods) {
            Level level{lod.error, {}};
            for (const ModelSubmesh& submesh : lod.submeshes) {
                auto mesh = prop->m_assets.mesh(submeshData(lod, submesh));
                if (!mesh) return Error{mesh.error()};
                const auto& [plain, lit] = materials.at(submesh.material);
                level.parts.push_back({*mesh, plain, lit});
            }
            levels.push_back(std::move(level));
        }
    }
    return prop;
}

void PropModel::draw(render::RenderScene& scene, std::string_view variant, const dvec3& position,
                     const quat& orientation, u32 viewportHeight, bool lit) const {
    const auto found = m_variants.find(variant);
    if (found == m_variants.end() || found->second.empty()) return;
    const f64 pixelsPerRadian = viewportHeight / (2.0 * std::tan(0.5 * f64{scene.camera.verticalFov}));
    const f64 allowed = glm::distance(position, scene.camera.position) * kPixelError / pixelsPerRadian;
    const Level* chosen = &found->second.front();
    for (const Level& level : found->second)
        if (level.error <= allowed) chosen = &level;
    for (const Part& part : chosen->parts) {
        render::MeshInstance i;
        i.mesh = part.mesh;
        i.material = lit ? part.lit : part.material;
        i.position = position;
        i.orientation = orientation;
        scene.instances.push_back(i);
    }
}

quat standingAt(const dvec3& position, f64 heading) {
    const dvec3 up = glm::normalize(position);
    const TangentFrame here = tangentFrame(up);
    const dvec3 forward = here.north * std::cos(heading) + here.east * std::sin(heading);
    return quat(glm::quat_cast(glm::dmat3(glm::cross(forward, up), up, -forward)));
}

} // namespace exo::game
