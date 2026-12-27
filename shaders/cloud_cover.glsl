// How much of the sun the clouds take from a point on the ground. Include after common.glsl, shared/scene.h and
// atmosphere.glsl. The wide shape of the cloud layer is the one clouds.comp draws (the same noise, sizes and drift),
// with the fine lumps left out: a shadow on the ground has soft edges anyway.
#ifndef EXO_CLOUD_COVER_GLSL
#define EXO_CLOUD_COVER_GLSL
#include "cloud_noise.glsl"

float cloudShadow(FrameData frame, vec3 position) {
    Clouds c = frame.clouds;
    if (c.bottomRadius <= 0.0) return 0.0;
    vec3 origin = position - frame.atmosphere.center; // from the planet's centre
    float r = length(origin);
    float mu = dot(origin, frame.sunDirection) / r;
    float middle = mix(c.bottomRadius, c.topRadius, 0.25);
    if (r >= middle || mu <= 0.0) return 0.0;
    // Where the ray to the sun crosses the lower part of the layer.
    float t = -r * mu + sqrt(max(r * r * (mu * mu - 1.0) + middle * middle, 0.0));
    vec3 q = origin + frame.sunDirection * t + c.drift;
    float footprint = 100.0;
    vec3 bend = q / kSwirlSize;
    vec3 swirled = q + (vec3(valueNoise(bend), valueNoise(bend + 31.4), valueNoise(bend + 71.9)) - 0.5) * kSwirlSize;
    float climate = fractal(swirled / kClimateSize, 4, 1e6) - 0.5;
    float weather = fractal(swirled / kWeatherSize, 4, kWeatherSize / footprint) - 0.5;
    float clump = fractal(q / kClumpSize, 3, kClumpSize / (28.0 * footprint)) - 0.5;
    float room = min(4.0 * c.coverage * (1.0 - c.coverage), 1.0);
    float coverage = clamp(c.coverage + room * (climate * 2.4 + weather * 1.6 + clump * 2.0), 0.0, 1.0);
    if (coverage <= 0.0) return 0.0;
    float shape = clamp((fractal(q / kShapeSize, 2, kShapeSize / (8.0 * footprint)) - 0.5) * 1.8 + 0.55, 0.0, 1.0);
    // The sun near the horizon passes under and between; its shadow fades in.
    return smoothstep(0.0, 0.35, shape - (1.0 - coverage)) * smoothstep(0.02, 0.15, mu);
}

#endif
