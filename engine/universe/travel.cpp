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

// Straight for the target, unless a body is in the way. A planet that either end circles is passed at a tangent, and
// the body being left is climbed away from and around, which counts for more.
dvec3 TravelDrive::direction(f64 seconds) const {
    const dvec3 target = toTarget(seconds);
    const dvec3 ship = m_system.state(m_state.reference, seconds).position + m_state.offset;
    dvec3 ahead = glm::normalize(target);
    // Whether flying `ahead` passes within `keepOut` of the body's middle, short of the target.
    const auto blocks = [&](u32 body, dvec3& up, f64& height, f64& rise, f64& keepOut) {
        const dvec3 out = ship - m_system.state(body, seconds).position;
        height = glm::length(out);
        up = out / height;
        keepOut = m_system.bodies[body].desc.radius * (1.0 + kClearance);
        rise = glm::dot(ahead, up);
        return rise < 0.0 && height * height * (1.0 - rise * rise) <= keepOut * keepOut &&
               -rise * height <= glm::length(target);
    };
    const auto across = [](const dvec3& up) {
        return glm::cross(up, std::abs(up.y) < 0.9 ? dvec3(0, 1, 0) : dvec3(1, 0, 0));
    };
    dvec3 up;
    f64 height = 0.0, rise = 0.0, keepOut = 0.0;
    for (const u32 end : {m_state.from, m_state.to}) {
        const u32 planet = m_system.planetOf(end);
        if (planet == m_state.from || planet == m_state.to || !blocks(planet, up, height, rise, keepOut)) continue;
        // Aim beside it, on the side the straight line already leans to.
        dvec3 aside = up - ahead * rise;
        if (glm::length(aside) < 1e-6) aside = across(ahead);
        const dvec3 past = m_system.state(planet, seconds).position + glm::normalize(aside) * (1.1 * keepOut);
        ahead = glm::normalize(past - ship);
    }
    if (m_state.reference != m_state.to && blocks(m_state.from, up, height, rise, keepOut)) {
        dvec3 level = ahead - up * rise;
        if (glm::length(level) < 1e-6) level = across(up);
        return glm::normalize(glm::normalize(level) + up);
    }
    return ahead;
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
