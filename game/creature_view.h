#pragma once
// The animals in the game: keeps the ecosystem around the camera alive and adds its bodies and tracks to the scene.
#include "ecosystem/body.h"
#include "render/renderer.h"
#include "render_assets.h"

#include <array>
#include <memory>
#include <string>

namespace exo::game {

class CreatureView {
public:
    // Between Device::beginFrame and endFrame. `surface` must outlive the view.
    static Result<std::unique_ptr<CreatureView>> create(render::Renderer& renderer, const PlanetSurface& surface,
                                                        const std::string& assetDirectory);

    void update(f64 delta, const ecosystem::Observer& observer, const ecosystem::Sky& sky);
    // `camera` is in the planet surface frame.
    void render(render::RenderScene& scene, const dvec3& camera);

    // For scanning, sound and damage.
    [[nodiscard]] ecosystem::Ecosystem& ecosystem() { return *m_ecosystem; }

private:
    struct Part {
        render::MeshHandle mesh;
        render::MaterialHandle material;
    };
    explicit CreatureView(render::Renderer& renderer) : m_assets(renderer) {}

    RenderAssets m_assets;
    std::unique_ptr<ecosystem::Ecosystem> m_ecosystem;
    std::array<std::vector<Part>, 3> m_bodies; // by BodyPlan
    Part m_print;
    std::vector<ecosystem::PartPose> m_poses;
    std::vector<ecosystem::Footprint> m_prints;
    f64 m_time = 0.0;
};

} // namespace exo::game
