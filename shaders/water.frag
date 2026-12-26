#version 460
// The sea seen from above: mirrors the sky and the sun by Fresnel's law, and lets the bed show through less and less,
// red first, the longer the way through the water.
#extension GL_GOOGLE_include_directive : require
#include "shared/water_draw.h"
#include "common.glsl"
#include "lighting.glsl"
#include "water_waves.glsl"

layout(push_constant, scalar) uniform Push { WaterPush pc; };

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inWrapped;
layout(location = 2) in vec3 inUp;
layout(location = 3) in float inDepth;
layout(location = 4) flat in uint inInstance;
layout(location = 5) in float inWaveDepth;

layout(location = 0, index = 0) out vec4 outLight;
layout(location = 0, index = 1) out vec4 outThrough; // of what is behind

// Clear coastal water, per metre, and the share of light that it sends back.
const vec3 kExtinction = vec3(0.45, 0.09, 0.063);
const vec3 kBodyAlbedo = vec3(0.004, 0.026, 0.045);

void main() {
    FrameData frame = pc.frame.v;
    WaterInstance t = pc.view.v.instances.v[inInstance];
    mat3 rows = mat3(t.row0.xyz, t.row1.xyz, t.row2.xyz);
    vec3 up = normalize(inUp);
    float footprint = max(length(fwidth(inWrapped)), 1e-3); // metres under a pixel, roughly
    WaterWavesBuffer waves = pc.view.v.waves; // a copy, free of the block's readonly
    WaterSurfacePoint wave = waterWaves(waves, inWrapped, up, inWaveDepth, footprint);
    vec3 normal = normalize(wave.normal * rows);
    vec3 worldUp = normalize(up * rows);
    vec3 v = normalize(-inPosition);
    // Ripples smaller than a pixel: their slopes turn a sharp mirror into a broad one.
    float roughness = mix(0.06, 0.28, smoothstep(0.0, 7.0, log2(footprint * 4.0)));
    float nDotV = dot(normal, v);
    if (nDotV < 0.05) { // a wave's far side, which the nearer one would hide
        normal = normalize(normal + v * (0.05 - nDotV));
        nDotV = 0.05;
    }
    float grazing = pow(1.0 - clamp(nDotV, 0.0, 1.0), 5.0);
    float fresnel = 0.02 + (max(1.0 - roughness * 2.0, 0.02) - 0.02) * grazing;

    float sun = sunOverHorizon(frame, inPosition);
    if (sun > 0.0) sun *= sunShadow(frame, inPosition, worldUp);
    vec3 sunlight = frame.sunIlluminance * sun;
    vec3 sky = frame.ambientLuminance; // uniform luminance of the sky
    vec3 mirrored = sky;
    Atmosphere a = frame.atmosphere;
    if (a.bottomRadius > 0.0) {
        vec3 fromCenter = inPosition - a.center;
        float r = max(length(fromCenter), a.bottomRadius);
        float mu = dot(fromCenter, frame.sunDirection) / length(fromCenter);
        sunlight *= sunTransmittance(frame, a, r, mu);
        sky = readTable(frame.skyLightLut, sunAltitudeParameters(a, r, mu), kSkyLightSize) * frame.sunIlluminance;
        vec3 direction = reflect(-v, normal);
        // Downward reflections would hit another wave, which shows the sky near the horizon.
        direction = normalize(direction + worldUp * max(0.02 - dot(direction, worldUp), 0.0));
        vec3 origin = fromCenter * (r / length(fromCenter));
        float tMin, tMax;
        bool ground;
        if (atmosphereSegment(a, origin, direction, tMin, tMax, ground))
            mirrored = marchAtmosphere(frame, a, origin, direction, tMin, tMax, 8, 2.0).light * frame.sunIlluminance;
        // The sea mirrors the night sky too.
        vec3 night = kNightSky * nightShare(mu);
        sky += night;
        mirrored += night * 0.5;
    }

    Surface water = Surface(vec3(0.0), normal, roughness, 0.0, 1.0, vec3(0.0));
    vec3 glint = shadeDirect(water, v, frame.sunDirection, sunlight);
    // Light back out of the water, as from a matte bed.
    vec3 body = kBodyAlbedo * (sunlight * max(dot(worldUp, frame.sunDirection), 0.0) / PI + sky);

    float depth = max(inDepth, 0.0);
    // The way down the sun's side and back up to the eye, refraction keeping both from growing too long.
    float way = depth * (1.0 + 1.0 / max(dot(worldUp, v), 0.35));
    vec3 through = exp(-kExtinction * way);
    float edge = smoothstep(0.0, 0.25, depth); // no hard line where the water meets the land
    fresnel *= edge;
    vec3 light = mirrored * fresnel + glint * edge + body * (1.0 - through) * (1.0 - fresnel);
    vec3 behind = through * (1.0 - fresnel);
    if (frame.debugView != 0u) {
        light = frame.debugView == 2u ? (normal * 0.5 + 0.5) / frame.exposure : vec3(0.0);
        behind = frame.debugView == 2u ? vec3(0.0) : vec3(1.0);
    }
    outLight = vec4(min(light, vec3(64000.0)), 1.0);
    outThrough = vec4(behind, 1.0);
}
