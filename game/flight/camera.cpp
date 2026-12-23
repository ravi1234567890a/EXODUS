#include "flight/camera.h"

#include <algorithm>
#include <cmath>

namespace exo::flight {

CameraPose FlightCamera::update(const KinematicState& ship, const PlanetSurface& surface, f64 delta, glm::dvec2 look) {
    // Head turn, returning to straight ahead after a moment without input.
    m_still = look == glm::dvec2(0.0) ? m_still + delta : 0.0;
    m_look += look;
    m_look.x = std::clamp(m_look.x, -3.14, 3.14);
    m_look.y = std::clamp(m_look.y, -1.3, 1.3);
    if (m_still > 1.0) m_look *= std::exp(-3.0 * delta);

    // The chase view lags the ship's turns a little, which is what makes rolling and pitching readable.
    if (!m_started) m_follow = ship.orientation;
    m_started = true;
    const f64 catchUp = view == View::Cockpit ? 1.0 : 1.0 - std::exp(-8.0 * delta);
    m_follow = glm::normalize(glm::slerp(m_follow, ship.orientation, catchUp));

    const dquat turn = glm::angleAxis(m_look.x, dvec3(0, 1, 0)) * glm::angleAxis(m_look.y, dvec3(1, 0, 0));
    CameraPose pose;
    pose.orientation = glm::normalize(m_follow * turn);
    if (view == View::Cockpit) {
        pose.position = ship.position + ship.orientation * dvec3(0.0, 0.9, -3.5);
        return pose;
    }
    // Behind and a little above, swinging round the ship with the head.
    pose.position = ship.position + pose.orientation * dvec3(0.0, 5.0, 26.0);

    // Never under the ground or the sea.
    const PlanetDesc& planet = surface.desc();
    const f64 radius = glm::length(pose.position);
    if (radius < planet.radius + planet.maxElevation + 2.0) {
        const dvec3 up = pose.position / radius;
        const f64 floor = physics::groundRadius(surface, up) + 1.5;
        if (radius < floor) pose.position = up * floor;
    }
    return pose;
}

} // namespace exo::flight
