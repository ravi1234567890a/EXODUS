// EXODUS noise: lattice hashing.
//
// There is no permutation table. Every lattice cell is hashed from its full 32-bit integer coordinates and the full
// 64-bit seed. The hash uses only 32-bit unsigned arithmetic, so a shader can reproduce it bit for bit without 64-bit
// integer support. That is why it differs from exo::hashLattice.
#pragma once

#include "core/random.h"

namespace exo::noise {

struct Hash2 {
    u32 a, b;
};

// A 64-bit seed spread over four well-mixed words. Prepare it once per field.
struct LatticeSeed {
    u32 x = 0, y = 0, z = 0, w = 0;
};
constexpr LatticeSeed prepareSeed(Seed seed) {
    const u64 a = mix64(seed.value), b = mix64(a ^ 0xD1B54A32D192ED03ull);
    return {static_cast<u32>(a), static_cast<u32>(a >> 32), static_cast<u32>(b), static_cast<u32>(b >> 32)};
}

// The three coordinates are scrambled side by side and then combined, because a chain of dependent multiplications is
// what limits the speed of noise. The xor-shift before combining matters: a purely linear combination would repeat
// exactly along some lattice vector. The last seed word enters late, so that no seed is a moved copy of another.
constexpr Hash2 hashCell(const LatticeSeed& seed, i32 ix, i32 iy, i32 iz) {
    u32 x = (static_cast<u32>(ix) ^ seed.x) * 0x9E3779B1u;
    u32 y = (static_cast<u32>(iy) ^ seed.y) * 0x85EBCA77u;
    u32 z = (static_cast<u32>(iz) ^ seed.z) * 0xC2B2AE3Du;
    x ^= x >> 15;
    y ^= y >> 14;
    z ^= z >> 16;
    u32 a = (x + z) * 0x27D4EB2Fu;
    a ^= a >> 15;
    u32 b = ((y ^ z) + a + seed.w) * 0x165667B1u;
    b ^= b >> 13;
    a = (a + b) * 0x9E3779B1u;
    a ^= a >> 16;
    b = (b ^ a) * 0x85EBCA77u;
    b ^= b >> 15;
    return {a, b};
}

} // namespace exo::noise
