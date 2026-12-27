// Bindless access and small helpers. Include after shared/scene.h.
#ifndef EXO_COMMON_GLSL
#define EXO_COMMON_GLSL
#extension GL_EXT_nonuniform_qualifier : require

layout(set = 0, binding = 0) uniform texture2D gTextures[];
layout(set = 0, binding = 1) uniform writeonly image2D gImages[]; // needs shaderStorageImageWriteWithoutFormat
layout(set = 0, binding = 2) uniform sampler gSamplers[4];
layout(set = 0, binding = 2) uniform samplerShadow gShadowSamplers[4]; // the same samplers, seen as comparing ones
#define SAMPLER_LINEAR_REPEAT 0
#define SAMPLER_LINEAR_CLAMP 1
#define SAMPLER_NEAREST_CLAMP 2
#define SAMPLER_SHADOW_COMPARE 3

const float PI = 3.14159265358979;

vec4 sampleTexture(uint index, uint samplerIndex, vec2 uv) {
    return texture(sampler2D(gTextures[nonuniformEXT(index)], gSamplers[samplerIndex]), uv);
}

vec3 decodeOctahedral(uint packed) {
    vec2 e = unpackSnorm2x16(packed);
    vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
    float t = max(-n.z, 0.0);
    n.xy += mix(vec2(t), vec2(-t), greaterThanEqual(n.xy, vec2(0.0)));
    return normalize(n);
}

#endif
