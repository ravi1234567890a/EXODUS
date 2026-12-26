#include "universe/travel.h"

#include <algorithm>
#include <cmath>

namespace exo::universe {

void TravelDrive::start(u32 from, u32 to, const dvec3& position, f64 seconds) {
    m_state = {};
    m_state.from = m_state.reference = from;
    m_state.to = to;
    m_state.offset = m_system.fromSurface(from, position, seconds);
}

f64 TravelDrive::arrivalRadius() const {
    const PlanetDesc& d = m_system.bodies[m_state.to].desc;
    return d.radius + d.maxElevation + kArrivalHeight;
}

dvec3 TravelDrive::toTarget(f64 seconds) const {
    if (m_state.reference == m_state.to) return -m_state.offset;
    return m_system.state(m_state.to, seconds).position - m_system.state(m_state.from, seconds).position -
           m_state.offset;
}

f64 TravelDrive::remaining(f64 seconds) const {
    return std::max(0.0, glm::length(toTarget(seconds)) - arrivalRadius());
}

// Straight for the target, unless the body being left is in the way: then up and around it.
dvec3 TravelDrive::direction(f64 seconds) const {
    const dvec3 ahead = glm::normalize(toTarget(seconds));
    if (m_state.reference == m_state.to) return ahead;
    const f64 height = glm::length(m_state.offset);
    const dvec3 up = m_state.offset / height;
    const f64 keepOut = m_system.bodies[m_state.from].desc.radius * (1.0 + kClearance);
    // Does the line to the target pass within `keepOut` of the middle?
    const f64 rise = glm::dot(ahead, up);
    if (rise >= 0.0 || (height * height * (1.0 - rise * rise) > keepOut * keepOut)) return ahead;
    dvec3 level = ahead - up * rise;
    if (glm::length(level) < 1e-6) level = glm::cross(up, std::abs(up.y) < 0.9 ? dvec3(0, 1, 0) : dvec3(1, 0, 0));
    return glm::normalize(glm::normalize(level) + up);
}

void TravelDrive::step(f64 dt, f64 seconds) {
    if (m_state.arrived || dt <= 0.0) return;

    // Measure from the target once it is the nearer of the two.
    if (m_state.reference == m_state.from && glm::length(toTarget(seconds)) < glm::length(m_state.offset)) {
        m_state.offset = -toTarget(seconds);
        m_state.reference = m_state.to;
    }

    const f64 left = remaining(seconds);
    const f64 behind = m_state.reference == m_state.from
                           ? std::max(0.0, glm::length(m_state.offset) - m_system.bodies[m_state.from].desc.radius)
                           : left;
    m_state.speed = std::max(kSlowest, kRate * std::min(behind, left));
    const f64 move = m_state.speed * dt;
    if (move >= left) {
        const dvec3 to = toTarget(seconds);
        m_state.offset = -glm::normalize(to) * arrivalRadius();
        m_state.reference = m_state.to;
        m_state.arrived = true;
        return;
    }
    m_state.offset += direction(seconds) * move;
}

dvec3 TravelDrive::position(f64 seconds) const {
    return m_system.toSurface(m_state.reference, m_state.offset, seconds);
}

dvec3 TravelDrive::heading(f64 seconds) const {
    return m_system.toSurface(m_state.reference, direction(seconds), seconds);
}

} // namespace exo::universe
