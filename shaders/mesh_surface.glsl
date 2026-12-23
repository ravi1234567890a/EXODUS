// The fragment shader of meshes, opaque and, with FOLIAGE defined, cut out or two-sided.
#include "shared/scene.h"
#include "common.glsl"
#include "lighting.glsl"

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

    // The back of a leaf has its normal turned towards the viewer, and the bitangent with it, so the map stays put.
    float side = 1.0;
#ifdef FOLIAGE
    if (!gl_FrontFacing) side = -1.0;
    float alpha = 1.0;
#endif
    vec3 geometric = normalize(inNormal) * side;

    Surface s;
    s.baseColor = m.baseColor;
    s.roughness = m.roughness;
    s.metallic = m.metallic;
    s.occlusion = 1.0;
    s.emissive = m.emissive;
    s.normal = geometric;
    if (m.baseColorTexture != NO_TEXTURE) {
        vec4 base = sampleTexture(m.baseColorTexture, SAMPLER_LINEAR_REPEAT, uv);
        s.baseColor *= base.rgb;
#ifdef FOLIAGE
        alpha = base.a;
#endif
    }
    if (m.ormTexture != NO_TEXTURE) {
        vec3 orm = sampleTexture(m.ormTexture, SAMPLER_LINEAR_REPEAT, uv).rgb;
        s.occlusion = orm.r;
        s.roughness *= orm.g;
        s.metallic *= orm.b;
    }
    if (m.normalTexture != NO_TEXTURE) {
        vec3 t = normalize(inTangent.xyz - s.normal * dot(inTangent.xyz, s.normal));
        vec3 b = cross(s.normal, t) * (inTangent.w * side);
        vec2 xy = sampleTexture(m.normalTexture, SAMPLER_LINEAR_REPEAT, uv).xy * 2.0 - 1.0; // BC5: rebuild z
        s.normal = normalize(xy.x * t + xy.y * b + sqrt(max(1.0 - dot(xy, xy), 0.0)) * s.normal);
    }

#ifdef FOLIAGE
    // After all sampling, so that neighbouring pixels still have their derivatives.
    if (alpha < m.alphaCutoff || (side < 0.0 && m.twoSided == 0u)) discard;
#endif
    outColor = vec4(shadeScene(pc.frame.v, s, geometric, inPosition), 1.0);
}
