#pragma once
// The player's ship: how it flies, lands, takes off and breaks. No window, input device or GPU in here.
//
// Gameplay contract: call setPilot() when the player boards or leaves, canDisembark() / exitPoint() / hatchPosition()
// for the hand-over, events() for missions and Heat, state() / restore() for saves, and set `upgrades`.
#include "flight/station.h"
#include "physics/contact.h"
#include "world/frames.h"
#include "world/planet.h"

#include <optional>
#include <vector>

namespace exo::flight {

// The planet's two frames: inertial, and the surface that turns with it.
struct PlanetFrames {
    FrameId inertial, surface;

    static PlanetFrames create(FrameTree& tree, FrameId parent, const PlanetDesc& planet);
    // Turns the surface frame to where it is `seconds` after the start.
    void setTime(FrameTree& tree, const PlanetDesc& planet, f64 seconds) const;
};

struct ShipControls {
    f64 throttle = 0; // -0.25..1; assisted: share of the speed limit, otherwise of the engines
    f64 strafe = 0;   // -1..1, right
    f64 lift = 0;     // -1..1, up
    f64 pitch = 0;    // -1..1, nose up
    f64 yaw = 0;      // -1..1, nose left
    f64 roll = 0;     // -1..1, roll left
    bool boost = false;
};

// How one kind of ship differs from another.
struct ShipTune {
    f64 speed = 1.0;  // times the assisted speed limit
    f64 armour = 1.0; // damage is divided by this
};

struct ShipUpgrades {
    bool engineCore = false; // without it the ship only makes short hops
};

enum class ShipEventType : u8 { EnteredAtmosphere, ReachedOrbit, Landed, TookOff, HardImpact, Destroyed };
struct ShipEvent {
    ShipEventType type;
    f64 speed = 0; // m/s, for Landed and HardImpact
};

// Everything a save needs. Position and motion are in the planet's surface frame.
struct ShipState {
    dvec3 position{0.0};
    dvec3 velocity{0.0};
    dquat orientation{1.0, 0.0, 0.0, 0.0};
    dvec3 angularVelocity{0.0};
    f64 throttle = 0;
    f64 hull = 1; // 1 intact, 0 destroyed
    bool gearDown = false;
    bool landed = false;
    bool assist = true;
};

struct Telemetry {
    f64 altitude = 0;       // metres above the mean radius
    f64 groundClearance = 0; // metres from the landing feet's level to the ground or sea below
    f64 speed = 0;          // m/s relative to the ground
    f64 verticalSpeed = 0;  // m/s, up positive
    f64 airDensity = 0;     // kg/m^3
    f64 noseTemperature = 0; // kelvin
    f64 speedLimit = 0;     // what full throttle asks for, assisted
    f64 slope = 0;          // rise over run of the ground under the gear; measured close to the ground only
    bool tooSteep = false;  // close to ground the gear cannot rest on: assistance will not set down here
    bool onGround = false;
    bool onWater = false;
};

class Ship {
public:
    static constexpr f64 kHopCeiling = 2000.0; // metres of ground clearance a ship without the engine core can climb to
    static constexpr f64 kHopSpeed = 250.0;    // m/s
    static constexpr f64 kGearHeight = 2.2;    // centre of mass above the feet
    static constexpr f64 kUprightTilt = 0.6;   // radians from vertical beyond which the ship is not "landed"
    static constexpr f64 kSteepestLanding = 0.35; // rise over run that assisted flight will still set down on

    Ship(const PlanetSurface& surface, FrameTree& frames, PlanetFrames planetFrames);

    ShipUpgrades upgrades;
    ShipTune tune;
    void repair() { m_hull = 1.0; }

    // Advances by one fixed step. Call PlanetFrames::setTime first.
    void step(const ShipControls& controls, f64 dt);

    void setPilot(bool present) { m_pilot = present; }
    [[nodiscard]] bool hasPilot() const { return m_pilot; }
    void toggleGear();
    void setAssist(bool on) { m_assist = on; }
    // The station overhead: the ship cannot pass through it, and with `slowForBerth` assisted flight slows down on
    // the way to its berth.
    void setStation(const std::optional<StationSite>& station, bool slowForBerth) {
        m_station = station;
        m_slowForBerth = slowForBerth;
    }
    [[nodiscard]] bool assist() const { return m_assist; }

    // Places the ship, at rest relative to the ground, `clearance` metres above it, level and facing `heading`
    // radians east of north. Zero clearance parks it.
    void placeAbove(const dvec3& direction, f64 clearance, f64 heading = 0);
    // Sets the ship down and lets it settle onto its gear, so that it rests with the slope of the ground.
    // Reports no events. False if it did not come to rest (too steep).
    bool park(const dvec3& direction, f64 heading = 0);

    [[nodiscard]] bool landed() const { return m_landed; }
    [[nodiscard]] bool gearDown() const { return m_gearDown; }
    [[nodiscard]] f64 hull() const { return m_hull; }
    [[nodiscard]] bool destroyed() const { return m_hull <= 0.0; }
    [[nodiscard]] const Telemetry& telemetry() const { return m_telemetry; }

    // In the frame the simulation is using now, which changes with altitude.
    [[nodiscard]] const KinematicState& body() const { return m_body; }
    [[nodiscard]] KinematicState surfaceState() const;
    // Position and orientation `alpha` (0..1) of the way from the previous step to this one, in the surface frame.
    [[nodiscard]] KinematicState interpolated(f64 alpha) const;

    // Events since the last call.
    [[nodiscard]] std::vector<ShipEvent> takeEvents();

    [[nodiscard]] ShipState state() const;
    void restore(const ShipState& s);

    [[nodiscard]] bool canDisembark() const;
    [[nodiscard]] dvec3 hatchPosition() const; // surface frame
    // Where the player appears on leaving: beside the hatch, on the ground, upright, at rest. Surface frame.
    [[nodiscard]] KinematicState exitPoint() const;

private:
    void substep(const ShipControls& c, f64 dt);
    void chooseFrame();
    void measure();
    void lookAhead(const ShipControls& c);
    void damage(f64 amount);
    [[nodiscard]] f64 tilt() const; // radians between the ship's up and the local vertical
    // Counts one strike however many points touch: only the worst speed within half a second matters.
    void impact(f64 speed, f64 harmless);
    void emit(ShipEventType type, f64 speed = 0) { m_events.push_back({type, speed}); }
    [[nodiscard]] bool inSurfaceFrame() const { return m_body.frame == m_planetFrames.surface; }

    const PlanetSurface& m_surface;
    FrameTree& m_frames;
    PlanetFrames m_planetFrames;
    KinematicState m_body;
    KinematicState m_previous, m_current; // surface frame, for interpolation

    std::vector<physics::ContactState> m_contacts;
    std::vector<ShipEvent> m_events;
    Telemetry m_telemetry;
    f64 m_hull = 1.0;
    f64 m_temperature = 0;
    f64 m_throttle = 0;
    f64 m_restTime = 0;
    f64 m_climb = 0;      // m/s of climb that assistance needs to clear the ground ahead
    f64 m_travel = 1;     // share of the wanted level speed allowed until the ship is off the ground
    f64 m_impactTime = 0;   // seconds left of the current strike
    f64 m_impactDamage = 0; // already taken for it
    bool m_gearDown = false;
    bool m_gearChosen = false; // the pilot moved the gear; no automatic change until the next landing
    bool m_landed = false;
    bool m_grounded = false; // has landed and not yet left the ground: one Landed and one TookOff per visit
    f64 m_touchSpeed = 0;    // m/s, the hardest contact of the landing in progress
    bool m_assist = true;
    std::optional<StationSite> m_station;
    bool m_slowForBerth = false;
    bool m_pilot = true;
    bool m_inAir = false;
};

} // namespace exo::flight
