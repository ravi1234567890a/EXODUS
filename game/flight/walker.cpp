#include "flight/walker.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/quaternion.hpp>

namespace exo::flight {

namespace {
constexpr f64 kDetail = 1.0; // metres: the same ground the ship's feet rest on

dvec3 level(const dvec3& v, const dvec3& up) { return v - up * glm::dot(v, up); }
} // namespace

void Walker::ground(const dvec3& direction, f64& floor, f64& water) const {
    const PlanetDesc& planet = m_surface.desc();
    const SurfaceSample s = m_surface.sample(direction, kDetail);
    floor = planet.radius + s.elevation;
    f64 surface = s.waterElevation;
    if (planet.hasOcean) surface = std::max(surface, planet.seaLevel);
    water = std::max(floor, planet.radius + surface);
}

void Walker::collide(std::span<const Hull> hulls, dvec3& feet, dvec3& along, f64& vertical) {
    const dvec3 up = glm::normalize(feet);
    for (const Hull& hull : hulls) {
        const dquat toModel = glm::conjugate(hull.orientation);
        // Two spheres, from a step above the feet to the top of the head. Each push frees the deepest box only.
        for (int pass = 0; pass < 4; ++pass)
            for (const f64 height : {kStepHeight + kRadius, kEyeHeight - kRadius + 0.1}) {
                const auto push =
                    physics::pushSphere(*hull.collider, toModel * (feet + up * height - hull.position), kRadius);
                if (!push) continue;
                const dvec3 normal = hull.orientation * push->normal;
                const dvec3 sideways = level(normal, up);
                const f64 flat = glm::length(sideways);
                if (flat > 0.5) { // a wall: slide along it
                    const dvec3 out = sideways / flat;
                    feet += out * (push->depth / flat);
                    along -= out * std::min(0.0, glm::dot(along, out));
                } else if (glm::dot(normal, up) < 0.0) { // a ceiling
                    feet -= up * push->depth;
                    vertical = std::min(vertical, 0.0);
                } else {
                    feet += up * push->depth;
                }
            }
    }
}

void Walker::place(const dvec3& position, const dvec3& facing, f64 pitch) {
    const dvec3 up = glm::normalize(position);
    f64 floor = 0, water = 0;
    ground(up, floor, water);
    // Out of its depth, the walker floats at wading depth.
    m_feet = m_previous = up * std::max(floor, water - kWadeDepth);
    m_velocity = dvec3(0.0);
    const dvec3 ahead = level(facing, up);
    m_heading = glm::length(ahead) > 1e-6 ? glm::normalize(ahead) : tangentFrame(up).north;
    m_pitch = glm::clamp(pitch, -1.5, 1.5);
    m_grounded = true;
}

void Walker::turn(glm::dvec2 by) {
    const dvec3 up = glm::normalize(m_feet);
    m_heading = glm::angleAxis(by.x, up) * m_heading;
    m_pitch = glm::clamp(m_pitch + by.y, -1.5, 1.5);
}

void Walker::step(const WalkInput& input, std::span<const Obstacle> obstacles, f64 dt,
                  std::span<const Hull> hulls) {
    m_previous = m_feet;
    const dvec3 up = glm::normalize(m_feet);
    const dvec3 right = glm::cross(m_heading, up);
    dvec3 wish = m_heading * input.forward + right * input.right;
    if (const f64 length = glm::length(wish); length > 1.0) wish /= length;
    wish *= input.run ? kRunSpeed : kWalkSpeed;

    f64 vertical = glm::dot(m_velocity, up);
    dvec3 along = level(m_velocity, up);
    const dvec3 change = wish - along;
    const f64 most = (m_grounded ? 30.0 : 3.0) * dt; // little to push against in the air
    along += glm::length(change) > most ? glm::normalize(change) * most : change;
    if (input.jump && m_grounded) {
        vertical = kJumpSpeed;
        m_grounded = false;
    }
    if (!m_grounded) vertical -= m_surface.desc().surfaceGravity * dt;

    dvec3 next = m_feet + (along + up * vertical) * dt;
    f64 support = 0; // radius of the highest obstacle underfoot
    for (const Obstacle& o : obstacles) {
        const dvec3 axis = glm::normalize(o.base);
        const dvec3 away = level(next - o.base, axis);
        const f64 distance = glm::length(away);
        if (distance >= o.radius + kRadius) continue;
        const f64 top = glm::length(o.base) + o.height;
        const f64 feet = glm::length(next);
        if (feet + kStepHeight >= top) {
            if (distance < o.radius) support = std::max(support, top);
        } else if (feet + kEyeHeight > glm::length(o.base)) {
            const dvec3 out = distance > 1e-6 ? away / distance : right;
            next += out * (o.radius + kRadius - distance);
            along -= out * std::min(0.0, glm::dot(along, out));
        }
    }

    collide(hulls, next, along, vertical);
    // Decks and ledges: the highest one under the body that is no more than a step above where the feet were, so
    // that a fall does not pass through a floor.
    const f64 from = std::max(glm::length(m_feet), glm::length(next)) + kStepHeight;
    for (const Hull& hull : hulls) {
        const dvec3 top = glm::normalize(next) * from;
        const dquat toModel = glm::conjugate(hull.orientation);
        const auto hit = physics::raycast(*hull.collider, toModel * (top - hull.position),
                                          toModel * -glm::normalize(next), from - glm::length(next) + kStepHeight);
        if (hit) support = std::max(support, from - hit->distance);
    }

    f64 floor = 0, water = 0, before = 0, waterBefore = 0;
    ground(glm::normalize(next), floor, water);
    ground(up, before, waterBefore);
    const f64 run = glm::length(level(next - m_feet, up));
    const bool wall = floor > glm::length(next) + 1e-3 && floor - before > kSteepest * run + 1e-4;
    const bool deep = water - floor > kWadeDepth && water - floor > waterBefore - before;
    if (wall || deep) { // stay where we are, but carry on falling or jumping
        next = up * glm::length(next);
        along = dvec3(0.0);
        floor = before;
        water = waterBefore;
    }

    const dvec3 nextUp = glm::normalize(next);
    const f64 rest = std::max({floor, water - kWadeDepth, support});
    const f64 radius = glm::length(next);
    // Follow the ground downhill rather than skipping off every bump.
    if (radius <= rest || (m_grounded && radius - rest < kStepHeight)) {
        next = nextUp * rest;
        vertical = 0;
        m_grounded = true;
    } else {
        m_grounded = false;
    }
    m_feet = next;
    m_velocity = level(along, nextUp) + nextUp * vertical;
    // Keep the heading level as the ground curves away underneath.
    m_heading = glm::normalize(level(m_heading, nextUp));
}

dvec3 Walker::eye(f64 alpha) const {
    const dvec3 feet = glm::mix(m_previous, m_feet, glm::clamp(alpha, 0.0, 1.0));
    return feet + glm::normalize(feet) * kEyeHeight;
}

dquat Walker::orientation() const {
    const dvec3 up = glm::normalize(m_feet);
    const dvec3 right = glm::normalize(glm::cross(m_heading, up));
    const dvec3 forward = std::cos(m_pitch) * m_heading + std::sin(m_pitch) * up;
    return glm::quat_cast(glm::dmat3(right, glm::cross(right, forward), -forward));
}

} // namespace exo::flight
