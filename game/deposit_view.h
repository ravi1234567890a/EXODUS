#pragma once
// The mineral deposits near the player, drawn with the models tools/assets/build_craft.py makes: one shape and surface
// for each mineral, so they can be told apart before they are scanned.
#include "gameplay/deposits.h"
#include "render/renderer.h"
#include "render_assets.h"

#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace exo::game {

class DepositView : NonCopyable {
public:
    // Between Device::beginFrame and endFrame. Without assets/models/deposits.emodel nothing is drawn.
    static Result<std::unique_ptr<DepositView>> create(render::Renderer& renderer, const std::string& assetDirectory);

    // The one aimed at (`target` is its id, 0 for none) is lit up.
    void render(render::RenderScene& scene, const PlanetSurface& surface,
                std::span<const gameplay::Deposit> deposits, u64 target, u32 viewportHeight) const;

private:
    struct Part {
        render::MeshHandle mesh;
        render::MaterialHandle material, lit;
    };
    struct Level {
        f32 error = 0.0f;
        std::vector<Part> parts;
    };
    explicit DepositView(render::Renderer& renderer) : m_assets(renderer) {}

    RenderAssets m_assets;
    std::map<std::string, std::vector<Level>, std::less<>> m_shapes; // by scannable; levels finest first
};

} // namespace exo::game
