#pragma once
// Kepler orbits. A body's place at any time comes straight from its orbital elements, so nothing is integrated, nothing
// drifts and a save only has to store the time.
//
// Axes: the reference plane is XZ with +Y north, as in the planet frame. An orbit with no inclination runs
// counterclockwise seen from +Y.
#include "core/types.h"

namespace exo::universe {

inline constexpr f64 kTwoPi = 6.283185307179586;

// Sine and cosine from + - * only, so that orbits are the same on every compiler (core/random.h). Accurate to about
// 1e-15 for angles within a few turns of zero.
void sinCos(f64 angle, f64& sine, f64& cosine);

struct Orbit {
    f64 semiMajorAxis = 0.0;      // metres
    f64 eccentricity = 0.0;       // 0 is a circle; solveKepler() is good below 0.5
    f64 inclination = 0.0;        // radians from the reference plane
    f64 ascendingNode = 0.0;      // radians about +Y from +X
    f64 periapsisAngle = 0.0;     // radians in the orbit plane from the ascending node
    f64 meanAnomalyAtEpoch = 0.0; // radians at time 0
    f64 period = 0.0;             // seconds; 0 means the body does not move
};

struct OrbitState {
    dvec3 position{0.0}; // metres from the body being orbited
    dvec3 velocity{0.0}; // metres per second
};

// Eccentric anomaly E with E - e sin E = meanAnomaly.
[[nodiscard]] f64 solveKepler(f64 meanAnomaly, f64 eccentricity);

[[nodiscard]] OrbitState orbitState(const Orbit& orbit, f64 seconds);

// Kepler's third law. `mu` is G times the mass of the body being orbited, in m^3/s^2.
[[nodiscard]] f64 orbitalPeriod(f64 semiMajorAxis, f64 mu);

} // namespace exo::universe
