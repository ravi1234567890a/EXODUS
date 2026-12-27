#include "flight/station.h"

#include <algorithm>
#include <cmath>
#include <optional>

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
    // Not from above, where the clamps would draw the ship through the station.
    const f64 height = (glm::conjugate(station.orientation) * (position - station.position)).y;
    return height <= kStationBerth.y + 3.0 && glm::distance(station.berth, position) <= kDockRange &&
           speed <= kDockSpeed;
}

f64 collide(const StationSite& station, const dvec3& from, KinematicState& ship) {
    if (!station.solid) return 0.0;
    // The ship as balls, body axes: nose, cabin, middle, tail, the two engines and the wing tips.
    struct Ball {
        dvec3 at;
        f64 radius;
    };
    static constexpr Ball kShip[] = {{{0.0, -0.4, -6.0}, 1.0}, {{0.0, 0.0, -3.5}, 1.5},  {{0.0, 0.2, 0.0}, 1.8},
                                     {{0.0, 0.2, 4.2}, 1.8},   {{-3.0, -0.2, 1.2}, 0.9}, {{3.0, -0.2, 1.2}, 0.9},
                                     {{-3.0, -0.2, 4.4}, 0.9}, {{3.0, -0.2, 4.4}, 0.9},  {{-5.2, -0.45, 3.0}, 0.4},
                                     {{5.2, -0.45, 3.0}, 0.4}};
    const dquat toModel = glm::conjugate(station.orientation);
    f64 hardest = 0.0;
    const auto stop = [&](const dvec3& normal) {
        const f64 into = -glm::dot(ship.velocity, normal);
        if (into <= 0.0) return;
        ship.velocity += normal * into;
        hardest = std::max(hardest, into);
    };
    // Swept first, so that nothing is jumped over at speed.
    const dvec3 travel = ship.position - from;
    if (const f64 length = glm::length(travel); length > 0.5) {
        const dvec3 way = toModel * (travel / length);
        f64 first = length;
        std::optional<dvec3> normal;
        for (const Ball& b : kShip) {
            const dvec3 start = toModel * (from + ship.orientation * b.at - station.position);
            if (const auto hit = physics::raycast(*station.solid, start, way, first + b.radius);
                hit && hit->distance - b.radius < first) {
                first = std::max(0.0, hit->distance - b.radius);
                normal = station.orientation * hit->normal;
            }
        }
        if (normal) {
            ship.position = from + travel * (first / length);
            stop(*normal);
        }
    }
    for (int round = 0; round < 4; ++round) {
        bool free = true;
        for (const Ball& b : kShip) {
            const dvec3 centre = toModel * (ship.position + ship.orientation * b.at - station.position);
            const auto push = physics::pushSphere(*station.solid, centre, b.radius);
            if (!push) continue;
            const dvec3 normal = station.orientation * push->normal;
            ship.position += normal * push->depth;
            stop(normal);
            free = false;
        }
        if (free) break;
    }
    return hardest;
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
