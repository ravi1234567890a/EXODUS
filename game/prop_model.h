#pragma once
// A small thing standing in the world, from assets/models/<name>.emodel (tools/assets/build_craft.py): mineral
// deposits, Wardens, crates and beacon masts. One model may hold several variants, picked by name when drawn.
#include "render/renderer.h"
#include "render_assets.h"

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace exo::game {

class PropModel : NonCopyable {
public:
    // Between Device::beginFrame and endFrame. A model that was never built draws nothing. `highlight` is light in
    // cd/m2 added to every surface when a copy is drawn lit; 0 where nothing is ever picked out.
    static Result<std::unique_ptr<PropModel>> create(render::Renderer& renderer, const std::string& assetDirectory,
                                                     const std::string& name, f32 highlight = 0.0f);

    // `scene.camera` must already be set, for the level of detail.
    void draw(render::RenderScene& scene, std::string_view variant, const dvec3& position, const quat& orientation,
              u32 viewportHeight, bool lit = false) const;

private:
    struct Part {
        render::MeshHandle mesh;
        render::MaterialHandle material, lit;
    };
    struct Level {
        f32 error = 0.0f;
        std::vector<Part> parts;
    };
    explicit PropModel(render::Renderer& renderer) : m_assets(renderer) {}

    RenderAssets m_assets;
    std::map<std::string, std::vector<Level>, std::less<>> m_variants; // levels finest first
};

// Upright at a place on the planet, its front (-Z) turned `heading` radians east of north.
[[nodiscard]] quat standingAt(const dvec3& position, f64 heading);

} // namespace exo::game
