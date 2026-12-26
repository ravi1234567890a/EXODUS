#include "flight/station.h"

#include <algorithm>
#include <cmath>

namespace exo::flight {

StationSite stationAbove(const PlanetDesc& planet, const dvec3& direction) {
    const dvec3 up = glm::normalize(direction);
    const TangentFrame here = tangentFrame(up);
    StationSite s;
    s.position = up * (planet.radius + std::max(kStationAltitude, planet.atmosphereHeight + 20e3));
    s.orientation = glm::quat_cast(glm::dmat3(here.east, up, -here.north));
    s.berth = s.position + s.orientation * kStationBerth;
    return s;
}

f64 approachSpeed(f64 distance) {
    constexpr f64 kBraking = 8.0, kSlowest = 30.0; // m/s^2 counted on, and the least it is held to
    return std::max(kSlowest, std::sqrt(2.0 * kBraking * std::max(0.0, distance - 0.5 * kDockRange)));
}

bool canDock(const StationSite& station, const dvec3& position, f64 speed) {
    return glm::distance(station.berth, position) <= kDockRange && speed <= kDockSpeed;
}

KinematicState dockingPose(const StationSite& station, const KinematicState& from, f64 seconds) {
    const f64 t = std::clamp(seconds / kDockSeconds, 0.0, 1.0);
    const f64 eased = t * t * (3.0 - 2.0 * t);
    KinematicState out = from;
    out.position = glm::mix(from.position, station.berth, eased);
    out.orientation = glm::slerp(from.orientation, station.orientation, eased);
    out.velocity = out.angularVelocity = dvec3(0.0);
    return out;
}

} // namespace exo::flight
