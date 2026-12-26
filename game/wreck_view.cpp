#include "wreck_view.h"

#include "core/log.h"
#include "model_mesh.h"

#include <cmath>
#include <map>
#include <sstream>

namespace exo::game {
namespace {
constexpr f64 kPixelError = 1.5; // largest error on screen of a coarser level of detail
constexpr f64 kHullRadius = 5.5, kHullHeight = 8.0; // metres: what of a wreck blocks a Warden's view
} // namespace

Result<std::unique_ptr<WreckView>> WreckView::create(render::Renderer& renderer, const std::string& assetDirectory,
                                                     const gameplay::Content& content,
                                                     std::span<const planet::PlacedSite> sites, f64 planetRadius) {
    auto anchors = Config::load(assetDirectory + "/models_anchors.ini");
    if (!anchors) return Error{anchors.error()};
    std::unique_ptr<WreckView> view(new WreckView(renderer));
    std::map<std::string, render::MaterialHandle> materials;

    for (const gameplay::Site& site : content.sites) {
        const planet::PlacedSite* placed = nullptr;
        for (const planet::PlacedSite& p : sites)
            if (p.id == site.id) placed = &p;
        if (!placed || site.model.empty()) continue;

        Wreck wreck;
        const dvec3 up = placed->direction;
        const TangentFrame here = tangentFrame(up);
        // The model's -Z is its front; its way in faces the other way.
        const dvec3 forward = here.north * std::cos(placed->heading) + here.east * std::sin(placed->heading);
        const dvec3 right = glm::cross(forward, up);
        wreck.orientation = glm::quat_cast(glm::dmat3(right, up, -forward));
        wreck.position = up * (planetRadius + placed->elevation);

        const auto anchor = [&](const std::string& name) -> Result<dvec3> {
            std::istringstream in(anchors->getString(site.model + "." + name));
            dvec3 p{0.0};
            if (!(in >> p.x >> p.y >> p.z))
                return Error{"models_anchors.ini has no " + name + " for " + site.model};
            return wreck.position + wreck.orientation * p;
        };

        gameplay::Landmark mark;
        mark.site = site.id;
        mark.scannable = site.scan;
        mark.instance = Seed{0}.child("wreck").child(site.id.c_str()).value;
        if (!site.scan.empty()) {
            auto at = anchor("scan");
            if (!at) return Error{at.error()};
            mark.scanPoint = *at;
        }
        Place spot{site.id, wreck.position + wreck.orientation * dvec3(19.0, 0.0, 12.0), {}};
        bool used = false;
        for (const auto& [id, thing] : content.interactables) {
            if (thing.site != site.id) continue;
            auto at = anchor(id);
            if (!at) return Error{at.error()};
            // The crate lies on the floor, off to one side of the thing to use, which is 1.2 m above it.
            spot.crate = Pose{*at + wreck.orientation * dvec3(1.7, -1.2, 0.6), quat(wreck.orientation)};
            gameplay::Landmark one = mark;
            one.interactable = id;
            one.usePoint = *at;
            view->m_landmarks.push_back(std::move(one));
            used = true;
        }
        if (!used) view->m_landmarks.push_back(mark);
        view->m_places.push_back(std::move(spot));

        for (i64 i = 1; i <= site.wardens; ++i) {
            auto at = anchor("guard_" + std::to_string(i));
            if (!at) return Error{at.error()};
            view->m_posts.push_back(*at);
        }
        for (const f64 along : {-10.0, 0.0, 10.0}) // the length of the hull
            view->m_occluders.push_back(
                {wreck.position + wreck.orientation * dvec3(0.0, 0.0, along), kHullRadius, kHullHeight});

        auto model = loadModel(assetDirectory + "/models/" + site.model + ".emodel");
        if (!model) {
            LOG_WARN("story", "{} is not drawn: {}", site.id, model.error());
            continue;
        }
        std::vector<render::MaterialHandle> handles;
        for (const std::string& name : model->materials) {
            if (!materials.contains(name)) {
                auto handle = view->m_assets.modelMaterial(assetDirectory, name);
                if (!handle) return Error{handle.error()};
                materials.emplace(name, *handle);
            }
            handles.push_back(materials.at(name));
        }
        const std::string boxes = assetDirectory + "/collision/" + site.model + ".ini";
        if (auto colliders = physics::loadColliders(boxes); !colliders)
            LOG_WARN("story", "{} is not solid: {}", site.id, colliders.error());
        else if (const auto found = colliders->find(model->variants.at(0).name); found != colliders->end())
            wreck.collider = std::move(found->second);
        else
            LOG_WARN("story", "{} is not solid: {} has no {}", site.id, boxes, model->variants.at(0).name);
        for (const ModelLod& lod : model->variants.at(0).lods) {
            Level level{lod.error, {}};
            for (const ModelSubmesh& submesh : lod.submeshes) {
                auto mesh = view->m_assets.mesh(submeshData(lod, submesh));
                if (!mesh) return Error{mesh.error()};
                level.parts.push_back({*mesh, handles.at(submesh.material)});
            }
            wreck.levels.push_back(std::move(level));
        }
        view->m_wrecks.push_back(std::move(wreck));
    }
    return view;
}

std::vector<flight::Hull> WreckView::hulls() const {
    std::vector<flight::Hull> hulls;
    for (const Wreck& wreck : m_wrecks)
        if (!wreck.collider.boxes.empty()) hulls.push_back({&wreck.collider, wreck.position, wreck.orientation});
    return hulls;
}

void WreckView::render(render::RenderScene& scene, u32 viewportHeight) const {
    const f64 pixelsPerRadian = viewportHeight / (2.0 * std::tan(0.5 * f64{scene.camera.verticalFov}));
    for (const Wreck& wreck : m_wrecks) {
        const f64 allowed = glm::distance(wreck.position, scene.camera.position) * kPixelError / pixelsPerRadian;
        const Level* chosen = &wreck.levels.front();
        for (const Level& level : wreck.levels)
            if (level.error <= allowed) chosen = &level;
        for (const Part& part : chosen->parts) {
            render::MeshInstance i;
            i.mesh = part.mesh;
            i.material = part.material;
            i.position = wreck.position;
            i.orientation = quat(wreck.orientation);
            scene.instances.push_back(i);
        }
    }
}

} // namespace exo::game
