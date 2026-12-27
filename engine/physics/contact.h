#pragma once
// Points of a body resting on, or striking, a planet's terrain. Each point is a push-only spring with damping, and
// friction that holds a parked craft still on a slope.
#include "physics/rigid_body.h"
#include "world/planet.h"

namespace exo::physics {

struct ContactPoint {
    dvec3 offset{0.0};     // body axes, from the centre of mass
    f64 stiffness = 2.6e5; // N/m
    f64 damping = 6.0e4;   // N s/m
    f64 friction = 0.8;    // Coulomb coefficient
};

// Carried between steps, one per point.
struct ContactState {
    bool touching = false;
    dvec3 anchor{0.0}; // where friction grips, in the surface frame
};

struct ContactResult {
    bool touching = false;
    f64 penetration = 0.0; // metres
    f64 impactSpeed = 0.0; // m/s into the ground, only on the step the point first touches
    bool water = false;
};

// Ground (or sea) radius under `direction`, from the planet's centre.
[[nodiscard]] f64 groundRadius(const PlanetSurface& surface, const dvec3& direction);

// `body` must be in the planet's rotating surface frame, where the ground stands still.
ContactResult applyContact(const PlanetSurface& surface, const KinematicState& body, const ContactPoint& point,
                           ContactState& state, Wrench& wrench);

} // namespace exo::physics
