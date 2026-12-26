#include "station_view.h"

#include "core/log.h"
#include "model_mesh.h"

#include <cmath>

namespace exo::game {

Result<std::unique_ptr<StationView>> StationView::create(render::Renderer& renderer,
                                                         const std::string& assetDirectory,
                                                         const flight::StationSite& site) {
    std::unique_ptr<StationView> view(new StationView(renderer, site));
    auto model = loadModel(assetDirectory + "/models/station.emodel");
    if (!model) {
        LOG_WARN("station", "the station is not drawn: {}", model.error());
        return view;
    }
    std::vector<render::MaterialHandle> materials;
    for (const std::string& name : model->materials) {
        auto material = view->m_assets.modelMaterial(assetDirectory, name);
        if (!material) return Error{material.error()};
        materials.push_back(*material);
    }
    const std::string boxes = assetDirectory + "/collision/station.ini";
    if (auto colliders = physics::loadColliders(boxes); !colliders)
        LOG_WARN("station", "the station is not solid: {}", colliders.error());
    else if (const auto found = colliders->find(model->variants.at(0).name); found != colliders->end()) {
        view->m_solid = std::move(found->second);
        view->m_site.solid = &view->m_solid;
    } else {
        LOG_WARN("station", "the station is not solid: {} has no {}", boxes, model->variants.at(0).name);
    }
    for (const ModelLod& lod : model->variants.at(0).lods) {
        Level level{lod.error, {}};
        for (const ModelSubmesh& submesh : lod.submeshes) {
            auto mesh = view->m_assets.mesh(submeshData(lod, submesh));
            if (!mesh) return Error{mesh.error()};
            level.parts.push_back({*mesh, materials.at(submesh.material)});
        }
        view->m_levels.push_back(std::move(level));
    }
    return view;
}

void StationView::render(render::RenderScene& scene, u32 viewportHeight) const {
    if (m_levels.empty()) return;
    // The coarsest level that stays within a pixel and a half.
    const f64 pixelsPerRadian = viewportHeight / (2.0 * std::tan(0.5 * f64{scene.camera.verticalFov}));
    const f64 allowed = glm::distance(m_site.position, scene.camera.position) * 1.5 / pixelsPerRadian;
    const Level* chosen = &m_levels.front();
    for (const Level& level : m_levels)
        if (level.error <= allowed) chosen = &level;
    for (const Part& part : chosen->parts) {
        render::MeshInstance i;
        i.mesh = part.mesh;
        i.material = part.material;
        i.position = m_site.position;
        i.orientation = quat(m_site.orientation);
        scene.instances.push_back(i);
    }
}

} // namespace exo::game
