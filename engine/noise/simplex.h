// EXODUS noise: 3D simplex gradient noise with an analytic gradient.
#pragma once

#include "noise/hash.h"
#include "noise/jet.h"

namespace exo::noise {

// Scale that keeps |simplex3| <= 1 for every possible choice of gradients.
inline constexpr f64 kSimplexScale = 107.65348;
// Root mean square of simplex3 over space and seeds. The mean is zero.
inline constexpr f64 kSimplexRms = 0.3886;

// Value and gradient at p, in lattice units (one feature is roughly one unit).
//
// - Deterministic: only + - * / sqrt and integer operations, which IEEE 754
//   rounds identically everywhere. Compile without fast-math and without FMA
//   contraction to keep results bit-identical between compilers.
// - Valid while |p| stays below about 1e9. Lattice indices are 32-bit.
// - The value and its first three derivatives are continuous.
[[nodiscard]] Jet simplex3(const dvec3& p, Seed seed);
// The same, for callers that evaluate one field many times and keep prepareSeed(seed).
[[nodiscard]] Jet simplex3(const dvec3& p, const LatticeSeed& preparedSeed);
// The portable kernel. simplex3 uses AVX2 when the CPU has it; tests check that the two agree to the last bit.
[[nodiscard]] Jet simplex3Reference(const dvec3& p, Seed seed);

} // namespace exo::noise
