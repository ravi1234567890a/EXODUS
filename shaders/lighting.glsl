// Lights a surface with the frame's sun, its shadows and the ambient stand-in. Shared by every opaque material.
// Include after shared/scene.h and common.glsl.
#ifndef EXO_LIGHTING_GLSL
#define EXO_LIGHTING_GLSL
#include "brdf.glsl"
#include "atmosphere.glsl"
#include "cloud_cover.glsl"

const vec3 kBounceAlbedo = vec3(0.24, 0.20, 0.15);

// Tent filter over 5x5 texels in nine bilinear comparisons (Castano, "Shadow Mapping Summary", 2013).
float filterShadow(uint atlas, vec2 uv, float depth) {
    vec2 size = vec2(textureSize(sampler2D(gTextures[atlas], gSamplers[SAMPLER_NEAREST_CLAMP]), 0));
    vec2 position = uv * size;
    vec2 base = floor(position + 0.5);
    vec2 f = position + 0.5 - base;
    base -= 0.5;
    vec3 wx = vec3(4.0 - 3.0 * f.x, 7.0, 1.0 + 3.0 * f.x);
    vec3 wy = vec3(4.0 - 3.0 * f.y, 7.0, 1.0 + 3.0 * f.y);
    vec3 ox = vec3((3.0 - 2.0 * f.x) / wx.x - 2.0, (3.0 + f.x) / wx.y, f.x / wx.z + 2.0);
    vec3 oy = vec3((3.0 - 2.0 * f.y) / wy.x - 2.0, (3.0 + f.y) / wy.y, f.y / wy.z + 2.0);
    float sum = 0.0;
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 3; ++x)
            sum += wx[x] * wy[y] *
                   textureLod(sampler2DShadow(gTextures[atlas], gShadowSamplers[SAMPLER_SHADOW_COMPARE]),
                              vec3((base + vec2(ox[x], oy[y])) / size, depth), 0.0);
    return sum / 144.0;
}

// Fraction of the sun left by shadow casters. `normal` is the geometric one.
float sunShadow(FrameData frame, vec3 position, vec3 normal) {
    if (frame.shadowAtlas == NO_TEXTURE) return 1.0;
    float grazing = sqrt(clamp(1.0 - dot(normal, frame.sunDirection) * dot(normal, frame.sunDirection), 0.0, 1.0));
    float light = 0.0, remaining = 1.0;
    for (uint i = 0u; i < SHADOW_CASCADES; ++i) {
        ShadowCascade c = frame.cascades[i];
        // Moves the lookup off the surface by about the filter's radius, so a surface does not shadow itself.
        vec4 p = vec4(position + normal * c.texelMetres * (0.5 + 2.0 * grazing), 1.0);
        vec3 s = vec3(dot(c.row0, p), dot(c.row1, p), dot(c.row2, p));
        float edge = max(abs(s.x), abs(s.y));
        if (edge >= 0.99 || s.z <= 0.0 || s.z > 1.0) continue; // the margin keeps the filter inside this quarter of the atlas
        vec2 uv = vec2(s.x, -s.y) * 0.25 + 0.25 + 0.5 * vec2(i & 1u, i >> 1);
        float weight = remaining * (1.0 - smoothstep(0.88, 0.98, edge));
        if (weight > 0.0) light += weight * filterShadow(frame.shadowAtlas, uv, s.z);
        remaining -= weight;
        if (remaining < 0.005) break;
    }
    return light + remaining; // beyond the last cascade nothing casts shadows
}

// Height of the sun's centre above the planet's horizon, in radians, seen from `position`.
float sunAboveHorizon(FrameData frame, vec3 position) {
    vec3 fromCenter = position - frame.planetCenter;
    float r = length(fromCenter);
    float ratio = min(frame.planetRadius / r, 1.0);
    return asin(clamp(dot(fromCenter / r, frame.sunDirection), -1.0, 1.0)) + acos(ratio);
}

// Fraction of the sun's disc above the horizon of a smooth planet: night, and the planet's shadow in space. Shadow
// maps cannot do this, because the far side of the planet is not drawn.
float sunOverHorizon(FrameData frame, vec3 position) {
    if (frame.planetRadius <= 0.0) return 1.0;
    return smoothstep(-frame.sunAngularRadius, frame.sunAngularRadius, sunAboveHorizon(frame, position));
}

// Luminance towards the camera, which is the origin of `position`, and in alpha the share of it that came from the
// surroundings (sky or ambient light), which ambient occlusion takes away from later.
vec4 shadeScene(FrameData frame, Surface s, vec3 geometricNormal, vec3 position) {
    // Debug views are divided by exposure so that tone mapping leaves them readable.
    float unexposed = 1.0 / frame.exposure;
    switch (frame.debugView) {
        case 1: return vec4(s.baseColor * unexposed, 0.0);
        case 2: return vec4((s.normal * 0.5 + 0.5) * unexposed, 0.0);
        case 3: return vec4(vec3(s.roughness) * unexposed, 0.0);
        case 4: return vec4(vec3(s.metallic) * unexposed, 0.0);
        case 5: return vec4(vec3(s.occlusion) * unexposed, 0.0);
        case 6:
            return vec4(vec3(sunOverHorizon(frame, position) * sunShadow(frame, position, geometricNormal)) * unexposed,
                        0.0);
        default: break;
    }
    vec3 v = normalize(-position);
    float sun = dot(s.normal, frame.sunDirection) > 0.0 ? sunOverHorizon(frame, position) : 0.0;
    if (sun > 0.0) sun *= sunShadow(frame, position, geometricNormal);
    vec3 sunlight = frame.sunIlluminance;
    vec3 ambient = frame.ambientLuminance;
    Atmosphere a = frame.atmosphere;
    if (a.bottomRadius > 0.0) {
        // The air takes the blue out of low sunlight and gives it back as sky light.
        vec3 up = position - a.center;
        float r = max(length(up), a.bottomRadius);
        float mu = dot(up, frame.sunDirection) / length(up);
        if (r < a.topRadius) {
            sunlight *= sunTransmittance(frame, a, r, mu);
            ambient = readTable(frame.skyLightLut, sunAltitudeParameters(a, r, mu), kSkyLightSize) *
                      frame.sunIlluminance;
        } else {
            ambient = vec3(0.0);
        }
    } else if (frame.planetRadius > 0.0) {
        // Without air, the stand-in for sky light fades through twilight (the sun 12 degrees below the horizon).
        ambient *= smoothstep(-0.21, 0.1, sunAboveHorizon(frame, position));
    }
    // Only near a planet with air: without it there is the stand-in above.
    if (a.bottomRadius > 0.0 && length(position - a.center) < a.topRadius)
        ambient += kNightSky * nightShare(dot(normalize(position - a.center), frame.sunDirection));
    if (a.bottomRadius > 0.0) {
        // Under a cloud the sun is dimmed, and what it lost arrives from the whole grey sky instead.
        float covered = cloudShadow(frame, position);
        sunlight *= 1.0 - 0.6 * covered;
        // A cloud is a far brighter and greyer source than the blue sky it hides.
        ambient = mix(ambient, vec3(dot(ambient, vec3(0.2126, 0.7152, 0.0722))), 0.6 * covered) * (1.0 + 1.3 * covered);
    }
    vec3 diffuseAround = ambient, mirrored = ambient;
    if (frame.planetRadius > 0.0) {
        // The sky is above and the lit ground below. Level ground sees only sky, so it is lit as before; walls, hulls
        // and the undersides of things also get the sunlight the ground sends back up, and metal has a horizon to
        // reflect. The ground's colour is a stand-in for whatever is really below.
        vec3 up = normalize(position - frame.planetCenter);
        vec3 ground = kBounceAlbedo * (ambient + sunlight * max(dot(up, frame.sunDirection), 0.0) *
                                                     sunOverHorizon(frame, position) / PI);
        diffuseAround = mix(ground, ambient, 0.5 + 0.5 * dot(s.normal, up));
        float horizon = smoothstep(-0.25, 0.25, dot(reflect(-v, s.normal), up));
        mirrored = mix(mix(ground, ambient, horizon), diffuseAround, s.roughness);
    }
    vec3 around = shadeAmbient(s, v, diffuseAround, mirrored);
    vec3 total = shadeDirect(s, v, frame.sunDirection, sunlight * sun) + around + s.emissive;
    // The lamp shines from the eye, so it casts no shadows that could be seen.
    if (frame.lamp > 0.0) total += shadeDirect(s, v, v, vec3(frame.lamp / max(dot(position, position), 9.0)));
    const vec3 luma = vec3(0.2126, 0.7152, 0.0722);
    return vec4(total, clamp(dot(around, luma) / max(dot(total, luma), 1e-6), 0.0, 1.0));
}

#endif
