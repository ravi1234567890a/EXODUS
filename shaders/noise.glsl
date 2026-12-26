// 3D simplex noise matching engine/noise. Hashes and lattice coordinates are exact; interpolation inside a cell is
// 32-bit float, so results differ from the CPU in the last digits. tests/gpu/noise_test.cpp states how much.
//
// A position is a lattice cell plus a small float offset, never one float vector: on a planet that would be good to
// only about 0.1 m. exo::noise::toLattice and Fractal::octavesAt make both on the CPU, in doubles.
#ifndef EXODUS_NOISE_GLSL
#define EXODUS_NOISE_GLSL
#extension GL_EXT_scalar_block_layout : require

// One octave of a Fractal around an origin. Same layout as exo::noise::LatticeOctave.
struct NoiseOctave {
    vec3 row0, row1, row2; // metres from the origin to lattice units
    float amplitude;       // includes the fractal's scale and the detail fade
    ivec3 cell;            // skewed lattice coordinates near the origin
    vec3 offset;           // from that cell to the origin, lattice units
    uvec4 seed;            // exo::noise::LatticeSeed
};

uvec2 noiseHash(uvec4 seed, ivec3 cell) {
    uvec3 v = (uvec3(cell) ^ seed.xyz) * uvec3(0x9E3779B1u, 0x85EBCA77u, 0xC2B2AE3Du);
    v ^= v >> uvec3(15, 14, 16);
    uint a = (v.x + v.z) * 0x27D4EB2Fu;
    a ^= a >> 15;
    uint b = ((v.y ^ v.z) + a + seed.w) * 0x165667B1u;
    b ^= b >> 13;
    a = (a + b) * 0x9E3779B1u;
    a ^= a >> 16;
    b = (b ^ a) * 0x85EBCA77u;
    b ^= b >> 15;
    return uvec2(a, b);
}

vec3 noiseGradient(uvec2 h) {
    vec2 p = vec2(ivec2(h)) * (1.0 / 2147483648.0);
    float z = (1.0 - abs(p.x)) - abs(p.y);
    if (z < 0.0) p = mix(vec2(1.0), vec2(-1.0), lessThan(p, vec2(0.0))) * (1.0 - abs(p.yx));
    // Inverse length as on the CPU: a fitted parabola and one Newton step.
    vec3 g = vec3(p, z);
    float q = dot(g, g);
    float y = 2.479154 + q * (-2.724523 + q * 1.257685);
    return g * (y * (1.5 - (0.5 * q) * (y * y)));
}

vec4 noiseCorner(vec3 d, ivec3 cell, uvec4 seed) {
    float t = max(0.5 - dot(d, d), 0.0);
    vec3 g = noiseGradient(noiseHash(seed, cell));
    float t2 = t * t, t4 = t2 * t2, along = dot(g, d);
    return vec4(t4 * along, t4 * g - (8.0 * t2 * t * along) * d);
}

// x: value within +-1. yzw: gradient per lattice unit. Keep |offset| small (tens of cells) for full precision.
vec4 simplexNoise(ivec3 cell, vec3 offset, uvec4 seed) {
    vec3 base = floor(offset + (offset.x + offset.y + offset.z) / 3.0);
    vec3 d0 = offset - (base - (base.x + base.y + base.z) / 6.0);
    ivec3 first = cell + ivec3(base);

    // Rank the coordinates to find which of the six tetrahedra holds the point.
    vec3 g = vec3(greaterThanEqual(d0.xyz, d0.yzx));
    vec3 l = 1.0 - g.zxy;
    vec3 s1 = min(g, l), s2 = max(g, l);

    vec4 n = noiseCorner(d0, first, seed);
    n += noiseCorner(d0 - s1 + 1.0 / 6.0, first + ivec3(s1), seed);
    n += noiseCorner(d0 - s2 + 1.0 / 3.0, first + ivec3(s2), seed);
    n += noiseCorner(d0 - 0.5, first + 1, seed);
    return n * 107.65348; // kSimplexScale
}

// One term of Fractal::fbm at `local` metres from the origin; add up the octaves. yzw: gradient per metre.
vec4 noiseOctave(NoiseOctave o, vec3 local) {
    vec3 p = vec3(dot(o.row0, local), dot(o.row1, local), dot(o.row2, local));
    vec4 n = simplexNoise(o.cell, p + o.offset, o.seed);
    return o.amplitude * vec4(n.x, o.row0 * n.y + o.row1 * n.z + o.row2 * n.w);
}

#endif
