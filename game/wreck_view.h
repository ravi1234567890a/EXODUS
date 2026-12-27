#pragma once
// What the story puts on the planet: draws the model at each site and says where on it things are scanned and used.
#include "flight/walker.h"
#include "gameplay/session.h"
#include "planet/sites.h"
#include "render/renderer.h"
#include "render_assets.h"

#include <memory>
#include <optional>
#include <span>
#include <string>

namespace exo::game {

class WreckView : NonCopyable {
public:
    // Between Device::beginFrame and endFrame. A model that was never built is left out with a warning; what is on
    // it can still be scanned and used.
    static Result<std::unique_ptr<WreckView>> create(render::Renderer& renderer, const std::string& assetDirectory,
                                                     const gameplay::Content& content,
                                                     std::span<const planet::PlacedSite> sites, f64 planetRadius);

    [[nodiscard]] const std::vector<gameplay::Landmark>& landmarks() const { return m_landmarks; }
    // Where the small things of a wreck stand: its distress mast, and a salvage job's crate if it has anything to use.
    struct Pose {
        dvec3 position{0.0};
        quat orientation{1.0f, 0.0f, 0.0f, 0.0f};
    };
    struct Place {
        std::string site;
        dvec3 mast{0.0}; // beside the wreck; only the direction from the planet's middle matters
        std::optional<Pose> crate;
    };
    [[nodiscard]] const std::vector<Place>& places() const { return m_places; }
    // Where the guards stand, and the hulls that hide the player from them.
    [[nodiscard]] const std::vector<dvec3>& guardPosts() const { return m_posts; }
    [[nodiscard]] const std::vector<gameplay::Occluder>& occluders() const { return m_occluders; }
    // What a walker can bump into and stand on. Valid as long as this view.
    [[nodiscard]] std::vector<flight::Hull> hulls() const;
    // `scene.camera` must already be set; positions are in the planet surface frame.
    void render(render::RenderScene& scene, u32 viewportHeight) const;

private:
    struct Part {
        render::MeshHandle mesh;
        render::MaterialHandle material;
    };
    struct Level {
        f32 error = 0.0f;
        std::vector<Part> parts;
    };
    struct Wreck {
        dvec3 position{0.0};
        dquat orientation{1.0, 0.0, 0.0, 0.0};
        std::vector<Level> levels; // finest first
        physics::Collider collider; // empty if there is no collision file
    };
    explicit WreckView(render::Renderer& renderer) : m_assets(renderer) {}

    RenderAssets m_assets;
    std::vector<Wreck> m_wrecks;
    std::vector<Place> m_places;
    std::vector<gameplay::Landmark> m_landmarks;
    std::vector<dvec3> m_posts;
    std::vector<gameplay::Occluder> m_occluders;
};

} // namespace exo::game
