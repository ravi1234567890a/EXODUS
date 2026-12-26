#include "deposit_view.h"

#include "core/log.h"
#include "model_mesh.h"

#include <cmath>

namespace exo::game {
namespace {
constexpr f64 kPixelError = 1.5;   // largest error on screen of a coarser level of detail
constexpr f32 kHighlight = 350.0f; // cd/m2 added to the deposit aimed at: enough to read in daylight
} // namespace

Result<std::unique_ptr<DepositView>> DepositView::create(render::Renderer& renderer,
                                                         const std::string& assetDirectory) {
    std::unique_ptr<DepositView> view(new DepositView(renderer));
    auto model = loadModel(assetDirectory + "/models/deposits.emodel");
    if (!model) {
        LOG_WARN("deposits", "mineral deposits are not drawn: {}", model.error());
        return view;
    }
    std::vector<std::pair<render::MaterialHandle, render::MaterialHandle>> materials; // as usual, and lit up
    for (const std::string& name : model->materials) {
        auto plain = view->m_assets.modelMaterial(assetDirectory, name);
        if (!plain) return Error{plain.error()};
        auto config = Config::load(assetDirectory + "/materials/" + name + ".material");
        if (!config) return Error{config.error()};
        auto definition = MaterialDef::fromConfig(*config);
        if (!definition) return Error{name + ": " + definition.error()};
        definition->emissive += vec3(kHighlight);
        materials.emplace_back(*plain, view->m_assets.adopt(renderer.addStreamedMaterial(*definition)));
    }
    for (const ModelVariant& variant : model->variants) {
        std::vector<Level>& levels = view->m_shapes[variant.name];
        for (const ModelLod& lod : variant.lods) {
            Level level{lod.error, {}};
            for (const ModelSubmesh& submesh : lod.submeshes) {
                auto mesh = view->m_assets.mesh(submeshData(lod, submesh));
                if (!mesh) return Error{mesh.error()};
                const auto& [plain, lit] = materials.at(submesh.material);
                level.parts.push_back({*mesh, plain, lit});
            }
            levels.push_back(std::move(level));
        }
    }
    return view;
}

void DepositView::render(render::RenderScene& scene, const PlanetSurface& surface,
                         std::span<const gameplay::Deposit> deposits, u64 target, u32 viewportHeight) const {
    const f64 pixelsPerRadian = viewportHeight / (2.0 * std::tan(0.5 * f64{scene.camera.verticalFov}));
    for (const gameplay::Deposit& d : deposits) {
        const auto shape = m_shapes.find(d.scannable);
        if (shape == m_shapes.end() || shape->second.empty()) continue;
        const dvec3 foot = d.direction * (surface.desc().radius + surface.elevation(d.direction, 1.0));
        const f64 allowed = glm::distance(foot, scene.camera.position) * kPixelError / pixelsPerRadian;
        const Level* chosen = &shape->second.front();
        for (const Level& level : shape->second)
            if (level.error <= allowed) chosen = &level;
        // Upright on the planet, each turned its own way.
        const TangentFrame here = tangentFrame(d.direction);
        const f64 turn = static_cast<f64>(d.id % 628) / 100.0;
        const dvec3 forward = here.north * std::cos(turn) + here.east * std::sin(turn);
        const quat facing(glm::quat_cast(glm::dmat3(glm::cross(forward, d.direction), d.direction, -forward)));
        for (const Part& part : chosen->parts) {
            render::MeshInstance i;
            i.mesh = part.mesh;
            i.material = d.id == target ? part.lit : part.material;
            i.position = foot;
            i.orientation = facing;
            scene.instances.push_back(i);
        }
    }
}

} // namespace exo::game
