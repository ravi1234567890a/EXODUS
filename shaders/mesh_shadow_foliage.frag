#version 460
#extension GL_GOOGLE_include_directive : require
#include "shared/scene.h"
#include "common.glsl"

layout(push_constant, scalar) uniform Push { ScenePush pc; };

layout(location = 0) in vec2 inUv;
layout(location = 1) flat in uint inMaterial;

void main() {
    Material m = pc.materials.v[inMaterial];
    if (m.alphaCutoff > 0.0 && m.baseColorTexture != NO_TEXTURE &&
        sampleTexture(m.baseColorTexture, SAMPLER_LINEAR_REPEAT, inUv * m.uvScale).a < m.alphaCutoff)
        discard;
}
