#include "flight/bike.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/quaternion.hpp>

namespace exo::flight {

namespace {
constexpr f64 kDetail = 1.0;               // metres: the same ground the walker stands on
constexpr f64 kFront = 1.05, kBack = 0.95; // the lift discs, metres ahead of and behind the origin
constexpr f64 kAcceleration = 21.0, kBraking = 36.0; // m/s^2
constexpr f64 kSteerSlow = 1.6, kSteerFast = 0.78;   // radians per second
constexpr f64 kGrip = 4.6;                           // how fast sideways drift dies, 1/s
constexpr f64 kSpring = 40.0, kDamping = 7.5;        // of the lift, 1/s^2 and 1/s
constexpr f64 kLiftRange = 4.0;                      // metres above the ground where the lift starts
constexpr f64 kHopSpeed = 7.5;                       // m/s

dvec3 level(const dvec3& v, const dvec3& up) { return v - up * glm::dot(v, up); }
} // namespace

Bike::Under Bike::under(const dvec3& point) const {
    const PlanetDesc& planet = m_surface.desc();
    const SurfaceSample s = m_surface.sample(glm::normalize(point), kDetail);
    f64 water = s.waterElevation;
    if (planet.hasOcean) water = std::max(water, planet.seaLevel);
    return {planet.radius + std::max(s.elevation, water), std::max(0.0, water - s.elevation)};
}

void Bike::place(const dvec3& position, const dvec3& facing) {
    const dvec3 up = glm::normalize(position);
    m_position = m_previous = up * (under(up).radius + kRideHeight);
    m_velocity = dvec3(0.0);
    const dvec3 ahead = level(facing, up);
    m_heading = glm::length(ahead) > 1e-6 ? glm::normalize(ahead) : tangentFrame(up).north;
    m_steer = m_pitch = m_roll = 0.0;
    m_grounded = true;
}

void Bike::step(const BikeInput& input, std::span<const Obstacle> obstacles, f64 dt, std::span<const Hull> hulls) {
    m_previous = m_position;
    const dvec3 up = glm::normalize(m_position);
    dvec3 right = glm::cross(m_heading, up);
    f64 ahead = glm::dot(m_velocity, m_heading), side = glm::dot(m_velocity, right);
    f64 climb = glm::dot(m_velocity, up);

    m_steer += (std::clamp(input.steer, -1.0, 1.0) - m_steer) * std::min(1.0, 7.0 * dt);
    // Turning is gentler the faster it goes; it can turn slowly where it floats.
    const f64 q = std::min(1.0, std::abs(ahead) / kSpeed);
    const f64 rate = glm::mix(kSteerSlow, kSteerFast, q) * (q < 0.08 ? 0.5 + 6.0 * q : 1.0);
    m_heading = glm::normalize(glm::angleAxis(-m_steer * rate * (ahead < -0.5 ? -1.0 : 1.0) * dt, up) * m_heading);
    right = glm::cross(m_heading, up);

    const f64 throttle = std::clamp(input.throttle, -1.0, 1.0);
    const f64 drag = (0.9 + 0.00035 * ahead * ahead) * dt;
    if (throttle > 0.02 && ahead < kSpeed * throttle)
        ahead = std::min(kSpeed * throttle, ahead + (ahead < 0 ? kBraking : kAcceleration) * throttle * dt);
    else if (throttle < -0.02 && ahead > kReverseSpeed * throttle)
        ahead = std::max(kReverseSpeed * throttle, ahead + (ahead > 0 ? kBraking : kAcceleration) * throttle * dt);
    else
        ahead = std::copysign(std::max(0.0, std::abs(ahead) - drag - (throttle == 0.0 ? std::abs(ahead) * dt : 0.0)),
                              ahead);
    side *= std::exp(-kGrip * dt);

    // The lift pushes off the highest thing under the discs, and only pushes.
    const f64 front = under(m_position + m_heading * kFront).radius;
    const f64 back = under(m_position - m_heading * kBack).radius;
    // A face steeper than it can ride is not ground to it, or the lift would carry it up a cliff.
    const f64 middle = under(m_position).radius;
    const f64 height = glm::length(m_position) -
                       std::max({std::min(front, middle + kSteepest * kFront),
                                 std::min(back, middle + kSteepest * kBack), middle});
    const f64 gravity = m_surface.desc().surfaceGravity;
    if (height < kLiftRange) {
        const f64 fade = std::min(1.0, (kLiftRange - height) / (kLiftRange - 1.5 * kRideHeight));
        climb += std::max(0.0, gravity + kSpring * (kRideHeight - height) - kDamping * climb) * fade * dt;
    }
    climb -= gravity * dt;
    m_grounded = height < 1.6 * kRideHeight;
    if (input.hop && m_grounded) climb = kHopSpeed;

    // A face too steep to ride up, or water too deep to cross, stops it.
    dvec3 along = m_heading * ahead + right * side;
    const f64 run = glm::length(along) * dt;
    if (run > 1e-9) {
        const dvec3 direction = glm::normalize(along);
        const Under here = under(m_position);
        const Under there = under(m_position + direction * (run + kFront));
        const bool cliff = there.radius - here.radius > kSteepest * (run + kFront) &&
                           there.radius > glm::length(m_position) - 0.5 * kRideHeight;
        if (cliff || (there.depth > kShallows && there.depth >= here.depth)) along = dvec3(0.0);
    }
    dvec3 next = m_position + (along + up * climb) * dt;

    for (const Obstacle& o : obstacles) {
        const dvec3 axis = glm::normalize(o.base);
        const dvec3 away = level(next - o.base, axis);
        const f64 distance = glm::length(away);
        const f64 above = glm::length(next) - glm::length(o.base);
        if (distance >= o.radius + kRadius || above > o.height + 0.3 || above < -1.0) continue;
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
    const f64 lowest = under(nextUp).radius + 0.45;
    if (glm::length(next) < lowest) {
        next = nextUp * lowest;
        climb = std::max(climb, 0.0);
    }
    m_position = next;
    m_velocity = level(along, nextUp) + nextUp * climb;
    m_heading = glm::normalize(level(m_heading, nextUp));
    const f64 blend = std::min(1.0, 8.0 * dt);
    m_pitch += (std::atan2(front - back, kFront + kBack) - m_pitch) * blend;
    m_roll += (m_steer * std::clamp(ahead / (0.4 * kSpeed), -1.0, 1.0) * 0.5 - m_roll) * blend;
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
