#version 460
#extension GL_GOOGLE_include_directive : require
#include "shared/scene.h"
#include "common.glsl"
#include "brdf.glsl"

layout(push_constant, scalar) uniform Push { ScenePush pc; };

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inTangent;
layout(location = 3) in vec2 inUv;
layout(location = 4) flat in uint inMaterial;
layout(location = 0) out vec4 outColor;

void main() {
    Material m = pc.materials.v[inMaterial];
    vec2 uv = inUv * m.uvScale;

    Surface s;
    s.baseColor = m.baseColor;
    s.roughness = m.roughness;
    s.metallic = m.metallic;
    s.occlusion = 1.0;
    s.emissive = m.emissive;
    s.normal = normalize(inNormal);
    if (m.baseColorTexture != NO_TEXTURE)
        s.baseColor *= sampleTexture(m.baseColorTexture, SAMPLER_LINEAR_REPEAT, uv).rgb;
    if (m.ormTexture != NO_TEXTURE) {
        vec3 orm = sampleTexture(m.ormTexture, SAMPLER_LINEAR_REPEAT, uv).rgb;
        s.occlusion = orm.r;
        s.roughness *= orm.g;
        s.metallic *= orm.b;
    }
    if (m.normalTexture != NO_TEXTURE) {
        vec3 t = normalize(inTangent.xyz - s.normal * dot(inTangent.xyz, s.normal));
        vec3 b = cross(s.normal, t) * inTangent.w;
        vec2 xy = sampleTexture(m.normalTexture, SAMPLER_LINEAR_REPEAT, uv).xy * 2.0 - 1.0; // BC5: rebuild z
        s.normal = normalize(xy.x * t + xy.y * b + sqrt(max(1.0 - dot(xy, xy), 0.0)) * s.normal);
    }

    vec3 v = normalize(-inPosition); // the camera is the origin
    vec3 luminance = shadeDirect(s, v, pc.frame.v.sunDirection, pc.frame.v.sunIlluminance) +
                     shadeAmbient(s, v, pc.frame.v.ambientLuminance) + s.emissive;

    // Debug views are divided by exposure so that tone mapping leaves them readable.
    float unexposed = 1.0 / pc.frame.v.exposure;
    switch (pc.frame.v.debugView) {
        case 1: luminance = s.baseColor * unexposed; break;
        case 2: luminance = (s.normal * 0.5 + 0.5) * unexposed; break;
        case 3: luminance = vec3(s.roughness) * unexposed; break;
        case 4: luminance = vec3(s.metallic) * unexposed; break;
        case 5: luminance = vec3(s.occlusion) * unexposed; break;
        default: break;
    }
    outColor = vec4(luminance, 1.0);
}
