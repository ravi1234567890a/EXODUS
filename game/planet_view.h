#pragma once
// The planet in the game: its surface, the streamed terrain and a free camera that flies from orbit to the ground.
#include "creature_view.h"
#include "jobs/jobs.h"
#include "landscape/planet_terrain.h"
#include "planet/earthlike.h"
#include "planet/sites.h"
#include "platform/input.h"
#include "render/renderer.h"
#include "render_assets.h"
#include "scenery.h"
#include "world/frames.h"

#include <memory>
#include <unordered_set>

namespace exo::game {

struct PlanetViewSettings {
    u64 seed = 7;
    f64 startAltitude = 3000.0; // metres above the ground
    f64 pixelError = 1.5;       // terrain detail: largest geometric error on screen
    u32 sceneryInstances = 40000; // most rocks and plants drawn in one frame, counted per material
    u64 sceneryTriangles = 6'000'000; // triangle budget for them, before shadows
    // Places the story needs, levelled into the ground. The first is where the game starts.
    std::vector<planet::SiteRequest> sites;
    // Set for a body without air, such as a moon: cratered ground of this size, with no water, rocks, plants, animals
    // or story. The seed above and the sites are then unused.
    std::optional<PlanetDesc> airless;
    // Set for a dry world with thin air: rust plains, dunes, mesas and canyons, with loose rock but no water, plants,
    // animals or story. The seed above and the sites are then unused.
    std::optional<PlanetDesc> desert;
    // Set for a frozen world with thin air: snowfields, frozen seas with cracks, and bare peaks, with loose rock but
    // no open water, plants, animals or story. The seed above and the sites are then unused.
    std::optional<PlanetDesc> ice;
    f64 sunlight = 1.0; // of what home gets; how far the eye opens on the ice world
    // Where the game starts when there are no sites: a unit vector in the surface frame. Unset picks a spot.
    std::optional<dvec3> startUp;
};

class PlanetView final : public landscape::PatchSink {
public:
    // Between Device::beginFrame and endFrame.
    static Result<std::unique_ptr<PlanetView>> create(render::Renderer& renderer, JobSystem& jobs, FrameId frame,
                                                      const std::string& assetDirectory,
                                                      const PlanetViewSettings& settings);
    ~PlanetView() override; // the renderer and the jobs must still exist

    void update(const Input& input, f64 delta);
    // Puts the camera where something else wants it, such as the ship's chase view. The free camera carries on
    // from there at the next update().
    void setCamera(const dvec3& position, const dquat& orientation);
    [[nodiscard]] std::shared_ptr<const PlanetSurface> sharedSurface() const { return m_surface; }
    // Towards the sun, in the planet surface frame.
    void setSun(const dvec3& direction) { m_sun = direction; }
    // Whether this is the Earth-like world, with plants, animals and the story.
    [[nodiscard]] bool living() const { return m_living; }
    // "moon", "desert" or "ice", as the game data names them; empty for the home planet.
    [[nodiscard]] const char* world() const { return m_living ? "" : m_icy ? "ice" : m_dusty ? "desert" : "moon"; }
    // Lets the animals carry on while something other than the free camera is in charge.
    // Rocks and other things that stop a walker.
    void solidsNear(const dvec3& position, f64 radius, std::vector<scatter::Solid>& out) const;
    // Keeps rocks and plants out of a circle, for what is built there. Positions in the planet surface frame.
    void keepClear(const dvec3& centre, f64 radius);
    void updateCreatures(f64 delta, const dvec3& position, f64 loudness, bool low);
    // Streams terrain for the camera and fills the scene. Between Device::beginFrame and endFrame.
    void render(render::RenderScene& scene, u32 viewportHeight, f64 delta);

    [[nodiscard]] f64 altitude() const;
    // For gameplay: the camera stands in for the player until walking is in.
    [[nodiscard]] const PlanetSurface& surface() const { return *m_surface; }
    [[nodiscard]] dvec3 position() const { return m_position; } // planet surface frame
    [[nodiscard]] dvec3 viewDirection() const { return orientation() * dvec3(0, 0, -1); }
    [[nodiscard]] f64 yaw() const; // radians east of north
    [[nodiscard]] f64 pitch() const;
    void setPose(const dvec3& position, f64 yaw, f64 pitch);
    [[nodiscard]] streaming::LayerStats stats() const { return m_terrain->stats(); }
    [[nodiscard]] u32 patchesDrawn() const { return m_drawn; }
    [[nodiscard]] CreatureView& creatures() { return *m_creatures; }
    [[nodiscard]] const std::vector<planet::PlacedSite>& sites() const { return m_sites; }
    [[nodiscard]] size_t objectsDrawn() const { return m_scenery ? m_scenery->objectsDrawn() : 0; }

    std::optional<u64> upload(const TerrainPatch& patch) override;
    void remove(u64 handle) override;
    [[nodiscard]] size_t bytesPerPatch() const override;

private:
    PlanetView(render::Renderer& renderer, FrameId frame) : m_renderer(renderer), m_assets(renderer), m_frame(frame) {}
    [[nodiscard]] dquat orientation() const;
    [[nodiscard]] dvec3 aboveDrawnGround(const dvec3& position) const;

    render::Renderer& m_renderer;
    RenderAssets m_assets; // the terrain's materials
    FrameId m_frame;
    u32 m_cells = 64;
    u32 m_uploadsLeft = 0; // this frame
    std::shared_ptr<const PlanetSurface> m_surface;
    std::vector<planet::PlacedSite> m_sites;
    // Destroyed from the bottom up: the terrain, then the scheduler, which hands its patches back to this sink.
    std::unique_ptr<streaming::JobSystemExecutor> m_executor;
    std::unique_ptr<streaming::Scheduler> m_scheduler;
    std::unique_ptr<landscape::PlanetTerrain> m_terrain;
    std::unique_ptr<CreatureView> m_creatures;
    std::unique_ptr<Scenery> m_scenery;

    dvec3 m_position{0.0};     // planet surface frame
    dvec3 m_heading{0, 0, -1}; // level with the ground
    f64 m_pitch = -0.25;
    std::optional<dquat> m_placed; // set by setCamera
    dvec3 m_sun{0, 1, 0};
    u32 m_drawn = 0;
    bool m_living = true;
    bool m_dusty = false; // thin air full of rust-coloured dust
    bool m_icy = false;   // thin, clear, cold air far from the sun
    f32 m_iceExposure = 14.0f;
};

} // namespace exo::game
