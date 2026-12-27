// The ocean's wave shape and the water vertex, a port of engine/terrain/water.cpp. tests/gpu/water_waves_test.cpp runs
// both on the same input: change them together.
//
// Positions come in two forms. `wrapped` is the planet position modulo WATER_PERIOD (the patch origin reduced in double
// precision, plus the vertex), which gives the wave phase. `up` is the unit radial direction, for which ordinary floats
// are enough.
#ifndef EXO_WATER_WAVES_GLSL
#define EXO_WATER_WAVES_GLSL
#include "shared/water.h"

struct WaterSurfacePoint {
    vec3 offset; // metres from the point on the flat sea
    vec3 normal; // planet axes
};

// `depth` is the water above the bed as the waves feel it (WaterVertex::waveDepth); waves die out as it falls to 0.
// `spacing` is the distance between mesh vertices (or a pixel's size): waves too short for it are faded out. 0 keeps all.
WaterSurfacePoint waterWaves(WaterWavesBuffer set, vec3 wrapped, vec3 up, float depth, float spacing) {
    const vec3 e1 = normalize(cross(abs(up.y) < 0.9 ? vec3(0, 1, 0) : vec3(1, 0, 0), up));
    const vec3 e2 = cross(up, e1);
    vec3 offset = vec3(0), t1 = e1, t2 = e2;
    for (uint i = 0u; i < WATER_WAVES; ++i) {
        const WaterWave w = set.w.wave[i];
        const float count = length(w.cycles);
        const float wavelength = WATER_PERIOD / count;
        const vec3 along = w.cycles / count;
        const vec3 t = along - up * dot(along, up); // the wave's direction on the ground; short where it runs upwards
        float fade = smoothstep(0.0, 4.0 * w.amplitude + 0.25, depth);
        if (spacing > 0.0) fade *= smoothstep(2.0, 4.0, wavelength / spacing);
        const float angle = 6.28318530718 * fract(dot(w.cycles, wrapped) / WATER_PERIOD - w.time);
        const float s = sin(angle), c = cos(angle);
        const float height = w.amplitude * dot(t, t) * fade;
        const vec3 side = t * (WATER_STEEPNESS * w.amplitude * fade);
        const vec3 wavenumber = t * (6.28318530718 / wavelength); // gradient of the angle along the ground
        offset += up * (height * s) + side * c;
        const vec3 change = up * (height * c) - side * s; // of the offset, per radian
        t1 += change * dot(wavenumber, e1);
        t2 += change * dot(wavenumber, e2);
    }
    return WaterSurfacePoint(offset, normalize(cross(t1, t2)));
}

// One vertex of a water patch (terrain::WaterVertex). `morph` is terrain::morphFactor with elevation = WaterVertex::level,
// `spacing` the patch's vertex spacing, `depth` and `parentDepths` the waveDepth fields. At morph 1 the vertex lies exactly on the parent's mesh, waves included.
// Returns the position relative to the patch origin.
WaterSurfacePoint waterVertex(WaterWavesBuffer set, vec3 wrappedOrigin, vec3 origin, vec3 position, vec3 morphOffset,
                              vec3 parentStep, float depth, vec2 parentDepths, float spacing, float morph) {
    WaterSurfacePoint p =
        waterWaves(set, wrappedOrigin + position, normalize(origin + position), depth, spacing);
    if (morph > 0.0) {
        // The parent draws a straight line between two of its vertices, so move those two and take the middle.
        const vec3 a = position + morphOffset - parentStep, b = position + morphOffset + parentStep;
        const WaterSurfacePoint pa =
            waterWaves(set, wrappedOrigin + a, normalize(origin + a), parentDepths.x, 2.0 * spacing);
        const WaterSurfacePoint pb =
            waterWaves(set, wrappedOrigin + b, normalize(origin + b), parentDepths.y, 2.0 * spacing);
        p.offset = mix(p.offset, 0.5 * (pa.offset + pb.offset), morph);
        p.normal = normalize(mix(p.normal, normalize(pa.normal + pb.normal), morph));
    }
    p.offset += position + morph * morphOffset;
    return p;
}

#endif
