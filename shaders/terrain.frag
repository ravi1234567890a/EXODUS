#version 460
// Terrain surface: picks materials from biome weights and slope, projects them along the planet's axes, and blends
// them by height, so that sand fills the gaps between stones instead of fading over them.
#extension GL_GOOGLE_include_directive : require
#include "shared/terrain.h"
#include "common.glsl"
#include "lighting.glsl"

layout(push_constant, scalar) uniform Push { TerrainPush pc; };

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec3 inUp;
layout(location = 3) in vec3 inTexturePosition;
layout(location = 4) in vec4 inWeights0;
layout(location = 5) in vec4 inWeights1;
layout(location = 6) flat in uint inInstance;
layout(location = 0) out vec4 outColor;

const uint kMaxLayers = 8u;
const float kNegligible = 0.02;
const float kHeightBlend = 0.25;     // depth over which two layers mix, as a fraction of their height range; far
                                     // away, where stones are smaller than a pixel, it widens to plain blending
const float kFirstScaleTiles = 4.0;  // the texture is enlarged beyond this many repeats from the camera ...
const float kScaleStep = 4.0;        // ... by this factor, again and again, to hide repetition ...
const float kMaxScaleSteps = 3.0;    // ... this many times. Must match kLargestTextureScale in terrain_renderer.h

uint gLayerCount = 0u;
uint gLayerMaterial[kMaxLayers];
float gLayerWeight[kMaxLayers];

void addLayer(uint material, float weight) {
    if (weight <= 0.0) return;
    for (uint i = 0u; i < gLayerCount; ++i)
        if (gLayerMaterial[i] == material) {
            gLayerWeight[i] += weight;
            return;
        }
    if (gLayerCount < kMaxLayers) {
        gLayerMaterial[gLayerCount] = material;
        gLayerWeight[gLayerCount++] = weight;
        return;
    }
    uint weakest = 0u;
    for (uint i = 1u; i < kMaxLayers; ++i)
        if (gLayerWeight[i] < gLayerWeight[weakest]) weakest = i;
    if (weight > gLayerWeight[weakest]) {
        gLayerMaterial[weakest] = material;
        gLayerWeight[weakest] = weight;
    }
}

// How one material is laid on the surface: up to three projection planes at up to two sizes.
struct Projection {
    float scale[2]; // repeats per metre
    float scaleWeight[2];
};
vec3 gPlaneWeight, gPosition, gDx, gDy, gFacing;

Projection projectionFor(Material m) {
    float repeats = length(inPosition) * m.terrainScale / kFirstScaleTiles;
    float step = clamp(log2(max(repeats, 1.0)) / log2(kScaleStep), 0.0, kMaxScaleSteps);
    float whole = floor(step);
    Projection p;
    p.scale[0] = m.terrainScale * pow(kScaleStep, -whole);
    p.scale[1] = p.scale[0] / kScaleStep;
    p.scaleWeight[1] = smoothstep(0.5, 1.0, step - whole);
    p.scaleWeight[0] = 1.0 - p.scaleWeight[1];
    return p;
}

// Texture coordinates on a plane, seen from outside: x to the right, y down as images are stored.
vec2 planeUv(int plane, vec3 p) {
    return plane == 0   ? vec2(-gFacing.x * p.z, -p.y)
           : plane == 1 ? vec2(p.x, gFacing.y * p.z)
                        : vec2(gFacing.z * p.x, -p.y);
}
vec4 samplePlane(uint texture_, int plane, float scale) {
    return textureGrad(sampler2D(gTextures[nonuniformEXT(texture_)], gSamplers[SAMPLER_LINEAR_REPEAT]),
                       planeUv(plane, gPosition) * scale, planeUv(plane, gDx) * scale, planeUv(plane, gDy) * scale);
}
// The surface normal expressed on a plane (x right, y up, z out), and back.
vec3 toPlane(int plane, vec3 n) {
    return plane == 0   ? vec3(-gFacing.x * n.z, n.y, gFacing.x * n.x)
           : plane == 1 ? vec3(n.x, -gFacing.y * n.z, gFacing.y * n.y)
                        : vec3(gFacing.z * n.x, n.y, gFacing.z * n.z);
}
vec3 fromPlane(int plane, vec3 t) {
    return plane == 0   ? vec3(gFacing.x * t.z, t.y, -gFacing.x * t.x)
           : plane == 1 ? vec3(t.x, gFacing.y * t.z, -gFacing.y * t.y)
                        : vec3(gFacing.z * t.x, t.y, gFacing.z * t.z);
}

float layerHeight(Material m) {
    if (m.heightTexture == NO_TEXTURE) return 0.5;
    Projection p = projectionFor(m);
    float h = 0.0;
    for (int s = 0; s < 2; ++s)
        for (int plane = 0; plane < 3; ++plane) {
            float w = gPlaneWeight[plane] * p.scaleWeight[s];
            if (w > 0.0) h += w * samplePlane(m.heightTexture, plane, p.scale[s]).r;
        }
    return h;
}

void addMaterial(inout Surface surface, Material m, float weight, vec3 normal) {
    Projection p = projectionFor(m);
    surface.emissive += weight * m.emissive;
    for (int s = 0; s < 2; ++s)
        for (int plane = 0; plane < 3; ++plane) {
            float w = weight * gPlaneWeight[plane] * p.scaleWeight[s];
            if (w <= 0.0) continue;
            vec3 color = m.baseColor, orm = vec3(1.0, m.roughness, m.metallic);
            if (m.baseColorTexture != NO_TEXTURE) color *= samplePlane(m.baseColorTexture, plane, p.scale[s]).rgb;
            if (m.ormTexture != NO_TEXTURE) orm *= samplePlane(m.ormTexture, plane, p.scale[s]).rgb;
            vec3 n = normal;
            if (m.normalTexture != NO_TEXTURE) {
                vec2 xy = samplePlane(m.normalTexture, plane, p.scale[s]).xy * 2.0 - 1.0;
                vec3 onPlane = toPlane(plane, normal);
                // Adds the slopes of the ground and of the texture ("whiteout" blending).
                n = fromPlane(plane, normalize(vec3(onPlane.xy + xy, onPlane.z * sqrt(max(1.0 - dot(xy, xy), 0.0)))));
            }
            surface.baseColor += w * color;
            surface.normal += w * n;
            surface.occlusion += w * orm.r;
            surface.roughness += w * orm.g;
            surface.metallic += w * orm.b;
        }
}

// Patches of lighter and darker ground, tens of metres across, so that open ground is not one flat sheet of colour. It
// is the material's own photograph laid 16 and 64 times larger (both fit the texture coordinates' wrap), compared with
// its average colour.
float broadVariation(Material m) {
    if (m.baseColorTexture == NO_TEXTURE) return 1.0;
    int plane = gPlaneWeight.y >= max(gPlaneWeight.x, gPlaneWeight.z) ? 1 : (gPlaneWeight.x > gPlaneWeight.z ? 0 : 2);
    const vec3 luma = vec3(0.2126, 0.7152, 0.0722);
    float mean = dot(textureLod(sampler2D(gTextures[nonuniformEXT(m.baseColorTexture)], gSamplers[SAMPLER_LINEAR_REPEAT]),
                                vec2(0.5), 16.0).rgb, luma);
    float a = dot(samplePlane(m.baseColorTexture, plane, m.terrainScale / 16.0).rgb, luma);
    float b = dot(samplePlane(m.baseColorTexture, plane, m.terrainScale / 64.0).rgb, luma);
    float ratio = a * b / max(mean * mean, 1e-4);
    return clamp(pow(ratio, 0.8), 0.6, 1.45);
}

void main() {
    gPosition = inTexturePosition;
    gDx = dFdx(inTexturePosition);
    gDy = dFdy(inTexturePosition);
    vec3 normal = normalize(inNormal);
    gFacing = mix(vec3(-1.0), vec3(1.0), greaterThanEqual(normal, vec3(0.0)));
    gPlaneWeight = normal * normal;
    gPlaneWeight *= gPlaneWeight;
    gPlaneWeight *= gPlaneWeight; // eighth power: mostly one plane, which is sharper and cheaper
    gPlaneWeight = max(gPlaneWeight / dot(gPlaneWeight, vec3(1.0)) - kNegligible, 0.0);
    gPlaneWeight /= dot(gPlaneWeight, vec3(1.0));

    TerrainView view = pc.view.v;
    TerrainInstance t = view.terrain.v[inInstance];
    float slope = 1.0 - clamp(dot(normal, normalize(inUp)), 0.0, 1.0);
    for (uint i = 0u; i < TERRAIN_PALETTE; ++i) {
        float w = i < 4u ? inWeights0[i] : inWeights1[i - 4u];
        if (w <= 0.0) continue;
        TerrainBiome biome = view.biomes.v[t.palette[i]];
        float steep = smoothstep(biome.slopeStart, biome.slopeEnd, slope);
        addLayer(biome.flatMaterial, w * (1.0 - steep));
        addLayer(biome.steepMaterial, w * steep);
    }

    // Height blending: a layer shows where its weight plus its height reaches near the highest one.
    if (gLayerCount > 1u) {
        // A pixel covers a metre or so by the time `far` is 1.
        float far = smoothstep(-3.0, 0.0, log2(max(length(gDx), length(gDy))));
        float plain[kMaxLayers] = gLayerWeight;
        float highest = 0.0;
        for (uint i = 0u; i < gLayerCount; ++i) {
            if (gLayerWeight[i] < kNegligible) {
                gLayerWeight[i] = 0.0;
                continue;
            }
            // The factor makes a layer's influence vanish smoothly with its weight.
            float h = layerHeight(view.materials.v[gLayerMaterial[i]]);
            gLayerWeight[i] += h * min(1.0, 4.0 * gLayerWeight[i]);
            highest = max(highest, gLayerWeight[i]);
        }
        for (uint i = 0u; i < gLayerCount; ++i)
            gLayerWeight[i] = mix(max(gLayerWeight[i] - highest + kHeightBlend, 0.0) / kHeightBlend, plain[i], far);
    }
    float total = 0.0;
    for (uint i = 0u; i < gLayerCount; ++i) total += gLayerWeight[i];

    Surface s = Surface(vec3(0.0), vec3(0.0), 0.0, 0.0, 0.0, vec3(0.0));
    for (uint i = 0u; i < gLayerCount; ++i)
        if (gLayerWeight[i] > 0.0) addMaterial(s, view.materials.v[gLayerMaterial[i]], gLayerWeight[i] / total, normal);
    uint strongest = 0u;
    for (uint i = 1u; i < gLayerCount; ++i)
        if (gLayerWeight[i] > gLayerWeight[strongest]) strongest = i;
    // Close by, the texture's own detail is enough, and the patches would only tint it.
    float away = smoothstep(20.0, 80.0, length(inPosition));
    if (gLayerCount > 0u && away > 0.0)
        s.baseColor *= mix(1.0, broadVariation(view.materials.v[gLayerMaterial[strongest]]), away);

    Instance instance = view.instances.v[inInstance];
    mat3 toWorldRows = mat3(instance.row0.xyz, instance.row1.xyz, instance.row2.xyz);
    s.normal = normalize(s.normal) * toWorldRows; // rows, so vector times matrix
    outColor = shadeScene(pc.frame.v, s, normal * toWorldRows, inPosition);
}
