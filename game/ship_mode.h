#pragma once
// The ship in the planet scene: steps the flight model, reads the controls, places the camera and draws the ship.
// The flying itself is in game/flight, which knows nothing about the renderer.
#include "flight/camera.h"
#include "flight/controls.h"
#include "gameplay/state.h"
#include "planet_view.h"
#include "platform/window.h"

#include <memory>

namespace exo::game {

class ShipMode {
public:
    // Parks the ship on flat ground near `view`'s camera. `frames` and `view` must outlive this.
    // Between Device::beginFrame and endFrame.
    static Result<std::unique_ptr<ShipMode>> create(render::Renderer& renderer, FrameTree& frames,
                                                    flight::PlanetFrames planetFrames, PlanetView& view, Input& input,
                                                    const Config& settings);

    void fixedUpdate(f64 step);
    // `window` may be null. Switches between the ship and the free camera, which freezes the ship.
    void update(const Input& input, Window* window, f64 delta, f64 alpha);
    void render(render::RenderScene& scene) const;
    void debugUi() const;

    [[nodiscard]] bool flying() const { return m_flying; }
    // The missions fit the engine core. `game.engine_core = 1` fits it from the start.
    void setEngineCore(bool fitted) { m_ship.upgrades.engineCore = fitted || m_coreFromStart; }
    // For missions and saves. restore() parks a new ship near `near` if the record holds none.
    [[nodiscard]] std::vector<flight::ShipEvent> takeEvents() { return m_ship.takeEvents(); }
    [[nodiscard]] gameplay::ShipRecord record() const;
    void restore(const gameplay::ShipRecord& record, const dvec3& near);

private:
    ShipMode(FrameTree& frames, flight::PlanetFrames planetFrames, PlanetView& view)
        : m_frames(frames), m_planetFrames(planetFrames), m_view(view), m_surface(view.sharedSurface()),
          m_ship(*m_surface, frames, planetFrames) {}

    FrameTree& m_frames;
    flight::PlanetFrames m_planetFrames;
    PlanetView& m_view;
    std::shared_ptr<const PlanetSurface> m_surface;
    flight::Ship m_ship;
    flight::FlightInput m_input;
    flight::FlightCamera m_camera;
    KinematicState m_drawn; // the ship between two steps, as this frame shows it
    render::MeshHandle m_hull, m_hullWithGear;
    render::MaterialHandle m_paint;
    f64 m_time = 0.0;
    bool m_flying = true;
    bool m_coreFromStart = false;
    bool m_captured = false;
};

} // namespace exo::game
