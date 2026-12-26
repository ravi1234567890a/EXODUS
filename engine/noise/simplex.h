// EXODUS noise: 3D simplex gradient noise with an analytic gradient.
#pragma once

#include "noise/hash.h"
#include "noise/jet.h"

namespace exo::noise {

// Scale that keeps |simplex3| <= 1 for every possible choice of gradients.
inline constexpr f64 kSimplexScale = 107.65348;
// Root mean square of simplex3 over space and seeds. The mean is zero.
inline constexpr f64 kSimplexRms = 0.3886;

// Coefficients of the parabola that starts the inverse square root of a gradient's length. Shared by all versions.
inline constexpr f64 kRootC0 = 2.479154, kRootC1 = -2.724523, kRootC2 = 1.257685;

// Value and gradient at p, in lattice units (one feature is roughly one unit).
//
// - Deterministic: only + - * / sqrt and integer operations, which IEEE 754
//   rounds identically everywhere. Compile without fast-math and without FMA
//   contraction to keep results bit-identical between compilers.
// - Valid while |p| stays below about 1e9. Lattice indices are 32-bit.
// - The value and its first three derivatives are continuous.
// - To sample many points, use the four-lane version in lanes.inl, which returns the same bits.
[[nodiscard]] Jet simplex3(const dvec3& p, Seed seed);
// The same, for callers that evaluate one field many times and keep prepareSeed(seed).
[[nodiscard]] Jet simplex3(const dvec3& p, const LatticeSeed& preparedSeed);
// The portable kernel. simplex3 uses AVX2 when the CPU has it; tests check that the two agree to the last bit.
[[nodiscard]] Jet simplex3Reference(const dvec3& p, Seed seed);

// Unit gradient of one lattice corner, as simplex3 uses it.
[[nodiscard]] dvec3 cornerGradient(const LatticeSeed& seed, i32 x, i32 y, i32 z);

// A position split for shaders/noise.glsl: an exact lattice corner and a small offset that 32-bit floats can hold.
struct LatticePoint {
    glm::ivec3 cell{0}; // skewed lattice coordinates
    vec3 offset{0.0f};  // from the cell's corner, lattice units
};
[[nodiscard]] LatticePoint toLattice(const dvec3& p);

} // namespace exo::noise
