#pragma once
// One rigid body: mass, a diagonal inertia tensor, and forces added up over a step.
#include "world/frames.h"

namespace exo::physics {

struct MassProperties {
    f64 mass = 1.0;     // kg
    dvec3 inertia{1.0}; // kg m^2 about the body axes through the centre of mass
};

struct Wrench {
    dvec3 force{0.0};  // N, frame axes, through the centre of mass
    dvec3 torque{0.0}; // N m, frame axes

    // A force applied at `offset` from the centre of mass (frame axes).
    void addAt(const dvec3& f, const dvec3& offset) {
        force += f;
        torque += glm::cross(offset, f);
    }
};

// Semi-implicit Euler: velocity first, then position. It keeps orbits from spiralling in or out.
// `acceleration` is added regardless of mass (gravity and the apparent forces of a rotating frame).
void integrate(KinematicState& s, const MassProperties& m, const Wrench& w, const dvec3& acceleration, f64 dt);

} // namespace exo::physics
