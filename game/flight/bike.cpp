#include "flight/bike.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/quaternion.hpp>

namespace exo::flight {

namespace {
constexpr f64 kDetail = 1.0;                     // metres: the same ground the walker stands on
constexpr f64 kFront = 1.05, kBack = 0.95;       // the lift discs, metres ahead of and behind the origin
constexpr f64 kAcceleration = 14.0, kBraking = 25.0, kDrag = 6.0; // m/s^2
constexpr f64 kTurnRate = 1.8;                   // radians per second at low speed

dvec3 level(const dvec3& v, const dvec3& up) { return v - up * glm::dot(v, up); }
f64 approach(f64 value, f64 target, f64 most) { return value + std::clamp(target - value, -most, most); }
} // namespace

f64 Bike::surfaceRadius(const dvec3& direction) const {
    const PlanetDesc& planet = m_surface.desc();
    const SurfaceSample s = m_surface.sample(direction, kDetail);
    f64 height = std::max(s.elevation, s.waterElevation);
    if (planet.hasOcean) height = std::max(height, planet.seaLevel);
    return planet.radius + height;
}

void Bike::place(const dvec3& position, const dvec3& facing) {
    const dvec3 up = glm::normalize(position);
    m_position = m_previous = up * (surfaceRadius(up) + kRideHeight);
    m_velocity = dvec3(0.0);
    const dvec3 ahead = level(facing, up);
    m_heading = glm::length(ahead) > 1e-6 ? glm::normalize(ahead) : tangentFrame(up).north;
    m_pitch = m_roll = 0.0;
}

void Bike::step(const BikeInput& input, std::span<const Obstacle> obstacles, f64 dt, std::span<const Hull> hulls) {
    m_previous = m_position;
    const dvec3 up = glm::normalize(m_position);
    dvec3 right = glm::cross(m_heading, up);
    f64 ahead = glm::dot(m_velocity, m_heading), side = glm::dot(m_velocity, right);
    f64 climb = glm::dot(m_velocity, up);

    // Turning is gentler the faster it goes, and needs no speed: the bike can spin where it floats.
    const f64 steer = std::clamp(input.steer, -1.0, 1.0);
    const f64 turn = steer * kTurnRate / (1.0 + std::abs(ahead) / 25.0) * (ahead < -0.5 ? -1.0 : 1.0);
    m_heading = glm::normalize(glm::angleAxis(-turn * dt, up) * m_heading);
    right = glm::cross(m_heading, up);

    const f64 throttle = std::clamp(input.throttle, -1.0, 1.0);
    const f64 top = input.boost ? kBoostSpeed : kSpeed;
    if (input.brake)
        ahead = approach(ahead, 0.0, kBraking * dt);
    else if (throttle > 0.02)
        ahead = approach(ahead, throttle * top, (ahead < 0 ? kBraking : kAcceleration) * dt);
    else if (throttle < -0.02)
        ahead = approach(ahead, throttle * kReverseSpeed, (ahead > 0 ? kBraking : kAcceleration) * dt);
    else
        ahead = approach(ahead, 0.0, kDrag * dt);
    side *= std::exp(-4.0 * dt); // a little drift

    // Float over the higher of what is under the two discs and what is coming.
    const auto under = [&](f64 along) { return surfaceRadius(glm::normalize(m_position + m_heading * along)); };
    const f64 front = under(kFront), back = under(-kBack), here = under(0.0);
    const f64 coming = under(kFront + std::max(0.0, ahead) * 0.15);
    const f64 rest = std::max({front, back, here, coming}) + kRideHeight;
    const f64 radius = glm::length(m_position);
    if (radius - rest > 1.5)
        climb -= m_surface.desc().surfaceGravity * dt; // off a ledge: fall until the lift catches it
    else
        climb += ((rest - radius) * 60.0 - climb * 12.0) * dt;

    dvec3 along = m_heading * ahead + right * side;
    dvec3 next = m_position + (along + up * climb) * dt;

    // Too steep a face stops it, whatever the speed.
    const f64 run = glm::length(along) * dt;
    if (run > 1e-9) {
        const dvec3 direction = glm::normalize(along);
        const f64 before = under(0.0);
        const f64 after = surfaceRadius(glm::normalize(m_position + direction * (run + kFront)));
        if (after - before > kSteepest * (run + kFront)) {
            along = dvec3(0.0);
            next = m_position + up * (climb * dt);
        }
    }

    for (const Obstacle& o : obstacles) {
        const dvec3 axis = glm::normalize(o.base);
        const dvec3 away = level(next - o.base, axis);
        const f64 distance = glm::length(away);
        const f64 height = glm::length(next) - glm::length(o.base);
        if (distance >= o.radius + kRadius || height > o.height + 0.3 || height < -1.0) continue;
        const dvec3 out = distance > 1e-6 ? away / distance : right;
        next += out * (o.radius + kRadius - distance);
        along -= out * std::min(0.0, glm::dot(along, out));
    }
    for (const Hull& hull : hulls) {
        const dquat toModel = glm::conjugate(hull.orientation);
        for (int pass = 0; pass < 4; ++pass) {
            const auto push = physics::pushSphere(*hull.collider, toModel * (next - hull.position), kRadius);
            if (!push) break;
            const dvec3 normal = hull.orientation * push->normal;
            const dvec3 sideways = level(normal, up);
            const f64 flat = glm::length(sideways);
            if (flat > 0.5) {
                const dvec3 out = sideways / flat;
                next += out * (push->depth / flat);
                along -= out * std::min(0.0, glm::dot(along, out));
            } else {
                next += normal * push->depth;
                climb = 0.0;
            }
        }
    }

    // Never into the ground, however hard the landing.
    const dvec3 nextUp = glm::normalize(next);
    const f64 lowest = surfaceRadius(nextUp) + 0.4;
    if (glm::length(next) < lowest) {
        next = nextUp * lowest;
        climb = std::max(climb, 0.0);
    }
    m_position = next;
    m_velocity = level(along, nextUp) + nextUp * climb;
    m_heading = glm::normalize(level(m_heading, nextUp));
    const f64 blend = std::min(1.0, 8.0 * dt);
    m_pitch += (std::atan2(front - back, kFront + kBack) - m_pitch) * blend;
    m_roll += (steer * std::clamp(ahead / kSpeed, -1.0, 1.0) * 0.45 - m_roll) * blend;
}

dvec3 Bike::position(f64 alpha) const { return glm::mix(m_previous, m_position, glm::clamp(alpha, 0.0, 1.0)); }

f64 Bike::speed() const { return glm::length(level(m_velocity, glm::normalize(m_position))); }

dquat Bike::orientation() const {
    const dvec3 up = glm::normalize(m_position);
    const dvec3 right = glm::normalize(glm::cross(m_heading, up));
    const dquat level = glm::quat_cast(glm::dmat3(right, glm::cross(right, m_heading), -m_heading));
    // Nose up about +X, then lean into the turn about the forward axis.
    return level * glm::angleAxis(m_pitch, dvec3(1, 0, 0)) * glm::angleAxis(m_roll, dvec3(0, 0, -1));
}

} // namespace exo::flight
