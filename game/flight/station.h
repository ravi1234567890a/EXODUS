#pragma once
// The station in orbit as flying sees it: where it hangs, how fast assisted flight comes in on it and when a ship can
// berth. It stands still over one place on the ground, above the air. The station's market is in game/gameplay.
#include "physics/collider.h"
#include "world/frames.h"
#include "world/planet.h"

namespace exo::flight {

struct StationSite {
    dvec3 position{0.0};                    // middle of the station, planet surface frame
    dquat orientation{1.0, 0.0, 0.0, 0.0};  // +Y away from the planet
    dvec3 berth{0.0};                       // where a berthed ship's centre is
    const physics::Collider* solid = nullptr; // the structure, in the model's space; must outlive whoever flies here
};

inline constexpr f64 kStationAltitude = 80e3; // metres above the mean radius; also at least this far above the air
inline constexpr dvec3 kStationBerth{0.0, -44.5, 0.0}; // in the model (tools/assets/build_craft.py, BERTH)
inline constexpr f64 kApproachRange = 50e3;             // metres within which assisted flight heeds a berth
inline constexpr f64 kDockRange = 150.0;                // metres from the berth
inline constexpr f64 kDockSpeed = 40.0;                 // m/s
inline constexpr f64 kDockSeconds = 3.0;                // the clamps take the ship in over this long

// Over the place in `direction` from the planet's centre.
[[nodiscard]] StationSite stationAbove(const PlanetDesc& planet, const dvec3& direction);
// The fastest assisted flight goes towards a berth this far off: slow enough to stop there.
[[nodiscard]] f64 approachSpeed(f64 distance);
[[nodiscard]] bool canDock(const StationSite& station, const dvec3& position, f64 speed);
// Keeps a ship out of the structure. It flew from `from` to `ship.position` (surface frame); if that runs into the
// station, the ship is put back against it and loses its speed into it. Returns that speed, 0 if nothing was hit.
[[nodiscard]] f64 collide(const StationSite& station, const dvec3& from, KinematicState& ship);
// Where the ship is `seconds` after the clamps took hold at `from`: eased into the berth, level with the station.
[[nodiscard]] KinematicState dockingPose(const StationSite& station, const KinematicState& from, f64 seconds);

} // namespace exo::flight
