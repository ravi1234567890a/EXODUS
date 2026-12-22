// EXODUS noise: a scalar together with its exact 3D gradient.
//
// Building terrain out of Jets means every derived quantity (warps, masks,
// ridges, blends) carries its analytic gradient by the chain rule, so terrain
// normals never need finite differences.
#pragma once

#include <cmath>

#include "core/types.h"

namespace exo::noise {

struct Jet {
    f64 value = 0.0;
    dvec3 gradient{0.0}; // with respect to the input position

    constexpr Jet() = default;
    constexpr Jet(f64 v) : value(v) {} // implicit: a constant has zero gradient
    constexpr Jet(f64 v, const dvec3& g) : value(v), gradient(g) {}
};

constexpr Jet operator+(const Jet& a, const Jet& b) { return {a.value + b.value, a.gradient + b.gradient}; }
constexpr Jet operator-(const Jet& a, const Jet& b) { return {a.value - b.value, a.gradient - b.gradient}; }
constexpr Jet operator-(const Jet& a) { return {-a.value, -a.gradient}; }
constexpr Jet operator*(const Jet& a, const Jet& b) {
    return {a.value * b.value, a.value * b.gradient + b.value * a.gradient};
}
constexpr Jet operator*(const Jet& a, f64 s) { return {a.value * s, a.gradient * s}; }
constexpr Jet operator*(f64 s, const Jet& a) { return a * s; }
constexpr Jet operator+(const Jet& a, f64 s) { return {a.value + s, a.gradient}; }
constexpr Jet operator+(f64 s, const Jet& a) { return a + s; }
constexpr Jet operator-(const Jet& a, f64 s) { return {a.value - s, a.gradient}; }
constexpr Jet operator-(f64 s, const Jet& a) { return {s - a.value, -a.gradient}; }
constexpr Jet& operator+=(Jet& a, const Jet& b) { return a = a + b; }

// Applies a scalar function, given its value and derivative at a.value.
constexpr Jet chain(const Jet& a, f64 value, f64 derivative) { return {value, derivative * a.gradient}; }

constexpr Jet square(const Jet& a) { return chain(a, a.value * a.value, 2.0 * a.value); }

// |a| with a rounded corner: sqrt(a^2 + eps). Smooth everywhere for eps > 0.
inline Jet softAbs(const Jet& a, f64 eps) {
    const f64 r = std::sqrt(a.value * a.value + eps);
    return chain(a, r, a.value / r);
}

// Cubic smoothstep with clamping. e0 > e1 is allowed and gives a falling ramp.
constexpr Jet smoothstep(f64 e0, f64 e1, const Jet& a) {
    const f64 inv = 1.0 / (e1 - e0);
    const f64 t = (a.value - e0) * inv;
    if (t <= 0.0) return Jet(0.0);
    if (t >= 1.0) return Jet(1.0);
    return chain(a, t * t * (3.0 - 2.0 * t), 6.0 * t * (1.0 - t) * inv);
}

constexpr Jet lerp(const Jet& a, const Jet& b, const Jet& t) { return a + (b - a) * t; }

} // namespace exo::noise
