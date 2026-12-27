// The value noise the cloud layer is made of, shared by clouds.comp, which draws it, and cloud_cover.glsl, which
// casts its shadow.
#ifndef EXO_CLOUD_NOISE_GLSL
#define EXO_CLOUD_NOISE_GLSL

const float kClimateSize = 450000.0; // wide belts and clear regions, seen from space
const float kSwirlSize = 320000.0;
const float kWeatherSize = 70000.0; // metres between the noise lattice points of the weather, the shapes and the edges
const float kClumpSize = 24000.0; // groups of clouds and the gaps between them
const float kShapeSize = 3500.0;
const float kTowerSize = 9000.0;
const float kLumpSize = 1100.0;
const float kDetailSize = 320.0;

float lattice(ivec3 cell) {
    uvec3 v = uvec3(cell) * uvec3(0x9E3779B1u, 0x85EBCA77u, 0xC2B2AE3Du);
    uint h = (v.x ^ (v.y >> 13) ^ v.y ^ (v.z << 7) ^ v.z) * 0x27D4EB2Fu;
    return float((h ^ (h >> 15)) * 0x165667B1u >> 8) / 16777216.0;
}

float valueNoise(vec3 p) {
    vec3 base = floor(p);
    vec3 f = p - base;
    f = f * f * (3.0 - 2.0 * f);
    ivec3 c = ivec3(base);
    return mix(mix(mix(lattice(c), lattice(c + ivec3(1, 0, 0)), f.x),
                   mix(lattice(c + ivec3(0, 1, 0)), lattice(c + ivec3(1, 1, 0)), f.x), f.y),
               mix(mix(lattice(c + ivec3(0, 0, 1)), lattice(c + ivec3(1, 0, 1)), f.x),
                   mix(lattice(c + ivec3(0, 1, 1)), lattice(c + ivec3(1, 1, 1)), f.x), f.y),
               f.z);
}

// 0..1, mostly near the middle. `resolved` is how many lattice spacings of the first octave a pixel is wide, inverted:
// octaves finer than the pixel give their average, 0.5, so that distant clouds do not break up into grain.
float fractal(vec3 p, int octaves, float resolved) {
    float sum = 0.0, weight = 0.5, total = 0.0;
    for (int i = 0; i < octaves; ++i) {
        float seen = clamp(resolved, 0.0, 1.0);
        sum += weight * (seen > 0.0 ? mix(0.5, valueNoise(p), seen) : 0.5);
        total += weight;
        weight *= 0.5;
        resolved /= 2.03;
        p = p * 2.03 + vec3(17.1, 5.3, 11.9);
    }
    return sum / total;
}

#endif
