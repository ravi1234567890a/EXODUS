#pragma once
// Draws the station in orbit.
#include "flight/station.h"
#include "render_assets.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace exo::game {

class StationView : NonCopyable {
public:
    // Without its model (tools/assets/build_craft.py) the station is there but not drawn. Between Device::beginFrame
    // and endFrame.
    static Result<std::unique_ptr<StationView>> create(render::Renderer& renderer, const std::string& assetDirectory,
                                                       const flight::StationSite& site);

    [[nodiscard]] const flight::StationSite& site() const { return m_site; }
    void render(render::RenderScene& scene, u32 viewportHeight) const;

private:
    StationView(render::Renderer& renderer, const flight::StationSite& site) : m_assets(renderer), m_site(site) {}

    struct Part {
        render::MeshHandle mesh;
        render::MaterialHandle material;
    };
    struct Level {
        f32 error = 0.0f; // metres from the finest level
        std::vector<Part> parts;
    };
    RenderAssets m_assets;
    flight::StationSite m_site;
    std::vector<Level> m_levels;   // finest first
    physics::Collider m_solid;     // assets/collision/station.ini; the site points at it
};

} // namespace exo::game
