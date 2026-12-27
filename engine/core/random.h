#pragma once
// Deterministic hashing and random numbers for world generation.
//
// Everything generated from a seed must be identical on every compiler and CPU, because saves store only
// differences from the generated world. Rules for generation code:
//   - integers and + - * / sqrt on doubles only; no std::sin/exp/pow (they differ between C runtimes)
//   - never std::rand, std::hash or <random> distributions (unspecified results)
#include "core/types.h"

namespace exo {

// SplitMix64 finaliser: every input bit affects every output bit.
constexpr u64 mix64(u64 x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

// A 64-bit seed. Child seeds are derived by name and index, never by adding a number: neighbouring seeds would give
// related worlds.
//   Seed planet = system.child("planet", index);
//   Seed craters = planet.child("craters");
struct Seed {
    u64 value = 0;

    [[nodiscard]] constexpr Seed child(const char* domain, u64 index = 0) const {
        u64 h = 0xCBF29CE484222325ull; // FNV-1a
        for (; *domain; ++domain) h = (h ^ static_cast<u8>(*domain)) * 0x100000001B3ull;
        return {mix64(mix64(value ^ mix64(h)) ^ mix64(~index))};
    }
    friend constexpr bool operator==(Seed, Seed) = default;
};

// Hash of an integer lattice point, for noise. No table, so no repetition inside the 64-bit range.
constexpr u64 hashLattice(Seed seed, i64 x, i64 y, i64 z) {
    return mix64(mix64(mix64(seed.value ^ static_cast<u64>(x)) ^ static_cast<u64>(y)) ^ static_cast<u64>(z));
}

constexpr f64 toUnitInterval(u64 bits) { return static_cast<f64>(bits >> 11) * 0x1.0p-53; } // [0, 1)

// An independent stream per Seed: give each purpose its own child seed, so that adding a random draw to one system
// never changes another.
class Random {
public:
    explicit constexpr Random(Seed seed) : m_state(seed.value) {}
    constexpr u64 nextU64() { return mix64(m_state++); }
    constexpr f64 next01() { return toUnitInterval(nextU64()); }
    constexpr f64 range(f64 lo, f64 hi) { return lo + (hi - lo) * next01(); }
    // Unbiased enough for content: bias is below n / 2^32.
    constexpr u32 below(u32 n) { return static_cast<u32>(((nextU64() >> 32) * n) >> 32); }

private:
    u64 m_state;
};

} // namespace exo
