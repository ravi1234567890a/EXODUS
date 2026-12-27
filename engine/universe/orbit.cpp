#include "universe/orbit.h"

#include <cmath>

namespace exo::universe {

void sinCos(f64 angle, f64& sine, f64& cosine) {
    // Reduce to [-pi/4, pi/4] with pi/2 split in two, then Taylor series.
    constexpr f64 kHalfPiHi = 1.5707963267948966, kHalfPiLo = 6.123233995736766e-17;
    const f64 quarter = std::floor(angle / kHalfPiHi + 0.5);
    const f64 r = (angle - quarter * kHalfPiHi) - quarter * kHalfPiLo;
    const f64 r2 = r * r;
    f64 s = 1.0, c = 1.0;
    for (int n = 16; n >= 2; n -= 2) {
        s = 1.0 - s * r2 / static_cast<f64>(n * (n + 1));
        c = 1.0 - c * r2 / static_cast<f64>(n * (n - 1));
    }
    s *= r;
    switch (static_cast<i64>(quarter) & 3) {
    case 0: sine = s, cosine = c; break;
    case 1: sine = c, cosine = -s; break;
    case 2: sine = -s, cosine = -c; break;
    default: sine = -c, cosine = s; break;
    }
}

f64 solveKepler(f64 meanAnomaly, f64 eccentricity) {
    f64 s = 0.0, c = 0.0;
    sinCos(meanAnomaly, s, c);
    f64 E = meanAnomaly + eccentricity * s;
    // Newton's method, a fixed number of steps so that every machine does the same arithmetic.
    for (int i = 0; i < 6; ++i) {
        sinCos(E, s, c);
        E -= (E - eccentricity * s - meanAnomaly) / (1.0 - eccentricity * c);
    }
    return E;
}

OrbitState orbitState(const Orbit& orbit, f64 seconds) {
    // Whole turns are dropped before the angle is formed, so precision holds after years of play.
    f64 turns = orbit.meanAnomalyAtEpoch / kTwoPi;
    if (orbit.period > 0.0) turns += std::fmod(seconds, orbit.period) / orbit.period;
    const f64 M = (turns - std::floor(turns)) * kTwoPi;

    const f64 e = orbit.eccentricity, a = orbit.semiMajorAxis;
    f64 sE = 0.0, cE = 0.0;
    sinCos(solveKepler(M, e), sE, cE);
    const f64 root = std::sqrt(1.0 - e * e);
    const f64 rate = orbit.period > 0.0 ? kTwoPi / orbit.period / (1.0 - e * cE) : 0.0; // dE/dt
    // In the orbit plane: x towards periapsis, y a quarter turn ahead.
    const f64 x = a * (cE - e), y = a * root * sE;
    const f64 vx = -a * sE * rate, vy = a * root * cE * rate;

    f64 sn = 0.0, cn = 0.0, si = 0.0, ci = 0.0, sw = 0.0, cw = 0.0;
    sinCos(orbit.ascendingNode, sn, cn);
    sinCos(orbit.inclination, si, ci);
    sinCos(orbit.periapsisAngle, sw, cw);
    const dvec3 node(cn, 0.0, -sn);               // towards the ascending node
    const dvec3 ahead(-sn * ci, si, -cn * ci);    // a quarter turn further along the orbit
    const dvec3 towards = node * cw + ahead * sw; // periapsis
    const dvec3 across = ahead * cw - node * sw;
    return {towards * x + across * y, towards * vx + across * vy};
}

f64 orbitalPeriod(f64 semiMajorAxis, f64 mu) {
    return kTwoPi * std::sqrt(semiMajorAxis * semiMajorAxis * semiMajorAxis / mu);
}

} // namespace exo::universe
