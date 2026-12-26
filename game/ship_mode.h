#pragma once
// The player in the planet scene, flying the ship or on foot: reads the controls, steps the flight model or the
// walker, places the camera and draws the ship. Flying and walking themselves are in game/flight, which knows nothing
// about the renderer.
#include "flight/bike.h"
#include "flight/camera.h"
#include "flight/controls.h"
#include "flight/station.h"
#include "flight/walker.h"
#include "gameplay/rules.h"
#include "gameplay/state.h"
#include "planet_view.h"
#include "render_assets.h"
#include "sound/soundscape.h"
#include "platform/window.h"

#include <map>
#include <memory>

namespace exo::game {

// What the in-game display shows about the ship and the player's place in or out of it.
struct ShipReadout {
    bool onFoot = false, freeCamera = false, landed = false, destroyed = false;
    bool gearDown = false, assist = false, tooSteep = false; // tooSteep: flying low over ground it cannot rest on
    bool canGetOut = false, canGetIn = false;
    f64 speed = 0, climb = 0, clearance = 0, altitude = 0; // metres and seconds
    f64 throttle = 0; // -0.25..1
    f64 hull = 1;     // 0..1
    dvec3 position{0.0}; // the ship, planet surface frame
    bool riding = false, canRide = false, hasBike = false;
    bool canGetOffBike = false; // riding slowly enough to step off
    bool docked = false, canDock = false;
    bool berthClosed = false; // at the station's berth, and it will not take the ship
    f64 bikeSpeed = 0;
    dvec3 bikePosition{0.0};
};

class ShipMode {
public:
    // Parks the ship on flat ground near `view`'s camera. `frames` and `view` must outlive this.
    // Between Device::beginFrame and endFrame.
    static Result<std::unique_ptr<ShipMode>> create(render::Renderer& renderer, FrameTree& frames,
                                                    flight::PlanetFrames planetFrames, PlanetView& view, Input& input,
                                                    const Config& settings, const std::string& assetDirectory);

    // The hover bike's model. Without it the bike works but is not drawn. Between Device::beginFrame and endFrame.
    [[nodiscard]] Status loadBike(const std::string& assetDirectory);
    // The models of the other ships that can be bought. A missing one is drawn as the first ship. Between
    // Device::beginFrame and endFrame.
    [[nodiscard]] Status loadShips(const std::string& assetDirectory, const std::vector<std::string>& models);
    // Which ship is being flown: its model and how it differs.
    void setShipType(const std::string& model, const flight::ShipTune& tune);
    void repair() { m_ship.repair(); }
    void fixedUpdate(f64 step);
    // `window` may be null. Handles getting in and out, and the free camera, which freezes ship and walker.
    void update(const Input& input, Window* window, f64 delta, f64 alpha);
    void render(render::RenderScene& scene) const;
    void debugUi() const;
    [[nodiscard]] ShipReadout readout() const;
    // What can be heard of the player and the ship. Leaves `scanning` to the caller.
    [[nodiscard]] Heard heard(const dvec3& sun) const; // `sun`: its direction, surface frame

    // The travel drive runs from above the air, or above the mountains where there is none, with the engine core.
    [[nodiscard]] bool canTravel() const;
    [[nodiscard]] dvec3 shipPosition() const { return m_ship.surfaceState().position; }
    [[nodiscard]] f64 hull() const { return m_ship.hull(); }
    // Puts the ship in the air, level and at rest, `clearance` metres above the view's camera, at the controls.
    // For arriving from another body; `hull` is what it left with.
    void arrive(f64 clearance, f64 hull);
    [[nodiscard]] bool flying() const { return !m_free && !m_onFoot; } // at the ship's controls
    [[nodiscard]] bool onFoot() const { return m_onFoot; } // out of the ship, walking or riding
    [[nodiscard]] bool riding() const { return m_riding; }
    // The hover bike is the player's once it is repaired. It then appears beside the ship, and stays where it is left.
    void setBikeOwned(bool owned);
    [[nodiscard]] gameplay::BikeRecord bikeRecord() const;
    void restoreBike(const gameplay::BikeRecord& record); // after restore()
    // Where the rider's head is, and which way the bike points. Only meaningful while riding.
    [[nodiscard]] dvec3 riderEye() const;
    [[nodiscard]] dvec3 bikeFacing() const { return m_bike.facing(); }
    // The station overhead, or none. `open`: whether it will take the ship in. "foot.use" docks and casts off.
    void setStation(const std::optional<flight::StationSite>& station, bool open);
    [[nodiscard]] bool docked() const { return m_docking.has_value(); }
    // The wrecks, for the walker. What they point at must live as long as this is updated.
    void setHulls(std::vector<flight::Hull> hulls) { m_hulls = std::move(hulls); }
    [[nodiscard]] bool freeCamera() const { return m_free; }
    // Whether the mouse steers or looks. The pause menu lets go of it and takes it back.
    [[nodiscard]] bool mouseCaptured() const { return m_captured; }
    void setMouseCaptured(Window* window, bool captured) {
        m_captured = captured;
        if (window) window->setMouseCaptured(captured);
    }
    // The missions fit the engine core. `game.engine_core = 1` fits it from the start.
    void setEngineCore(bool fitted) { m_ship.upgrades.engineCore = fitted || m_coreFromStart; }
    // For missions and saves. restore() parks a new ship near `player` if the record holds none, and puts the player
    // back on foot there if `onFoot` and the ship is on the ground.
    [[nodiscard]] std::vector<gameplay::ShipEvent> takeEvents();
    [[nodiscard]] gameplay::ShipRecord record() const;
    void restore(const gameplay::ShipRecord& record, const dvec3& player, bool onFoot);

private:
    ShipMode(render::Renderer& renderer, FrameTree& frames, flight::PlanetFrames planetFrames, PlanetView& view)
        : m_assets(renderer), m_frames(frames), m_planetFrames(planetFrames), m_view(view),
          m_surface(view.sharedSurface()), m_ship(*m_surface, frames, planetFrames), m_walker(*m_surface),
          m_bike(*m_surface) {}

    static constexpr f64 kBoardReach = 4.0;   // metres from the hatch
    static constexpr f64 kWreckSeconds = 4.0; // a wreck is left to be seen before it is replaced
    static constexpr f64 kRideReach = 3.0;    // metres from the bike
    static constexpr f64 kStepOffSpeed = 8.0; // m/s: faster than this, one stays on

    [[nodiscard]] bool canBoard() const;
    [[nodiscard]] bool canRide() const;
    void stepWalker(f64 step);
    void stepDocked(f64 step);
    void stepBike(f64 step);
    void stepOff(); // puts the walker down beside the bike
    void gatherObstacles(const dvec3& near, f64 radius); // rocks and plants
    void addShipObstacles();                              // the ship as upright cylinders
    void addShipHulls();                                  // the ship as its model's boxes, into m_walkerHulls
    void rideCamera(f64 alpha);
    void replaceWreck();

    RenderAssets m_assets;
    FrameTree& m_frames;
    flight::PlanetFrames m_planetFrames;
    PlanetView& m_view;
    std::shared_ptr<const PlanetSurface> m_surface;
    flight::Ship m_ship;
    flight::FlightInput m_input;
    flight::FlightCamera m_camera;
    KinematicState m_drawn; // the ship between two steps, as this frame shows it
    // What is drawn for the ship: assets/models/ship.emodel, or a plain stand-in when it has not been built.
    struct Part {
        render::MeshHandle mesh;
        render::MaterialHandle material;
    };
    struct Level {
        f32 error = 0.0f; // metres from the finest level
        std::vector<Part> parts;
    };
    struct Look {
        std::vector<Level> hull, gear; // finest first; gear is drawn only when it is down
    };
    [[nodiscard]] Result<Look> loadLook(const std::string& assetDirectory, const std::string& name);
    Look m_first;                        // assets/models/ship.emodel
    std::map<std::string, Look> m_looks; // the others, by model name
    std::string m_flown = "ship";
    bool m_standIn = false;            // the plain shape, whose mesh with gear includes the hull
    // Solid boxes of the model, from assets/collision/ship.ini. Empty without the model or the file.
    physics::Collider m_hullSolid, m_gearSolid;
    flight::Walker m_walker;
    flight::WalkInput m_walk;
    flight::Bike m_bike;
    flight::BikeInput m_ride;
    struct BikePart {
        render::MeshHandle mesh;
        render::MaterialHandle material;
    };
    std::vector<BikePart> m_bikeParts;
    std::vector<scatter::Solid> m_solids;    // reused every step
    std::vector<flight::Obstacle> m_obstacles;
    std::vector<flight::Hull> m_hulls;       // the wrecks
    std::vector<flight::Hull> m_walkerHulls; // the wrecks and the ship; reused every step
    std::vector<gameplay::ShipEvent> m_boarding; // events the flight model does not know of
    f64 m_time = 0.0;
    bool m_coreFromStart = false;
    f64 m_wrecked = 0.0; // seconds
    f64 m_alpha = 1.0;
    struct Docking {
        KinematicState from;
        f64 seconds = 0.0;
    };
    std::optional<flight::StationSite> m_station;
    std::optional<Docking> m_docking;
    bool m_stationOpen = false;
    bool m_onFoot = false;
    bool m_riding = false;
    bool m_bikePlaced = false;
    bool m_free = false;
    bool m_captured = false;
};

} // namespace exo::game
