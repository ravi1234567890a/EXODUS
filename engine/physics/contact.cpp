#include "physics/contact.h"

#include <algorithm>

namespace exo::physics {

namespace {
// Detail smaller than this is below the size of a landing foot.
constexpr f64 kContactWavelength = 1.0;
} // namespace

f64 groundRadius(const PlanetSurface& surface, const dvec3& direction) {
    const PlanetDesc& planet = surface.desc();
    f64 elevation = surface.elevation(direction, kContactWavelength);
    if (planet.hasOcean) elevation = std::max(elevation, planet.seaLevel);
    return planet.radius + elevation;
}

ContactResult applyContact(const PlanetSurface& surface, const KinematicState& body, const ContactPoint& point,
                           ContactState& state, Wrench& wrench) {
    ContactResult result;
    const PlanetDesc& planet = surface.desc();
    const dvec3 arm = body.orientation * point.offset;
    const dvec3 position = body.position + arm;
    const f64 radius = glm::length(position);
    if (radius > planet.radius + planet.maxElevation) {
        state.touching = false;
        return result;
    }
    const dvec3 up = position / radius;
    const SurfaceSample sample = surface.sample(up, kContactWavelength);
    const bool water = planet.hasOcean && sample.elevation < planet.seaLevel;
    const f64 ground = planet.radius + (water ? planet.seaLevel : sample.elevation);
    const dvec3 normal = water ? up : surfaceNormal(planet, up, sample);
    // Distance along the normal, taking the ground as a plane under the point.
    const f64 penetration = (ground - radius) * glm::dot(up, normal);
    if (penetration <= 0.0) {
        state.touching = false;
        return result;
    }
    const dvec3 velocity = body.velocity + glm::cross(body.angularVelocity, arm);
    const f64 into = glm::dot(velocity, normal);
    result = {true, penetration, state.touching ? 0.0 : std::max(0.0, -into), water};

    // Push only: the damper may soften the spring but never pull the point back down.
    const f64 push = std::max(0.0, point.stiffness * penetration - point.damping * into);

    const dvec3 slide = velocity - normal * into;
    if (!state.touching) state.anchor = position;
    dvec3 stretch = position - state.anchor;
    stretch -= normal * glm::dot(stretch, normal);
    dvec3 grip = -point.stiffness * stretch - point.damping * slide;
    const f64 limit = point.friction * push;
    const f64 length = glm::length(grip);
    if (length > limit && length > 0.0) {
        grip *= limit / length;
        state.anchor = position + grip / point.stiffness; // sliding: drag the anchor along
    }
    state.touching = true;
    wrench.addAt(normal * push + grip, arm);
    return result;
}

} // namespace exo::physics
