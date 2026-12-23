#include "physics/rigid_body.h"

namespace exo::physics {

void integrate(KinematicState& s, const MassProperties& m, const Wrench& w, const dvec3& acceleration, f64 dt) {
    s.velocity += (acceleration + w.force / m.mass) * dt;
    s.position += s.velocity * dt;

    // Euler's equations in body axes, where the inertia tensor is diagonal.
    const dquat toBody = glm::conjugate(s.orientation);
    dvec3 omega = toBody * s.angularVelocity;
    const dvec3 torque = toBody * w.torque;
    omega += (torque - glm::cross(omega, m.inertia * omega)) / m.inertia * dt;
    s.angularVelocity = s.orientation * omega;

    const f64 rate = glm::length(s.angularVelocity);
    if (rate > 1e-12)
        s.orientation = glm::normalize(glm::angleAxis(rate * dt, s.angularVelocity / rate) * s.orientation);
}

} // namespace exo::physics
