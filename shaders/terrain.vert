#version 460
#extension GL_GOOGLE_include_directive : require
#include "shared/terrain.h"
#include "common.glsl"
#include "terrain_vertex.glsl"

layout(push_constant, scalar) uniform Push { TerrainPush pc; };

layout(location = 0) out vec3 outPosition;
layout(location = 1) out vec3 outNormal; // planet axes, like the next two
layout(location = 2) out vec3 outUp;
layout(location = 3) out vec3 outTexturePosition;
layout(location = 4) out vec4 outWeights0;
layout(location = 5) out vec4 outWeights1;
layout(location = 6) flat out uint outInstance;

void main() {
    TerrainInstance t = pc.view.v.terrain.v[gl_InstanceIndex];
    TerrainGpuVertex v = t.vertices.v[gl_VertexIndex];
    TerrainPoint p = fetchTerrain(pc.view.v, pc.view.v.instances.v[gl_InstanceIndex], t, v, gl_VertexIndex);
    outPosition = p.position;
    outNormal = p.normal;
    outUp = normalize(t.origin + p.local);
    outTexturePosition = t.textureOrigin + p.local;
    // One weight per palette entry, because the four biomes differ between a triangle's vertices.
    vec4 weights = unpackUnorm4x8(v.weights);
    outWeights0 = outWeights1 = vec4(0.0);
    for (uint k = 0u; k < 4u; ++k) {
        uint entry = (v.morphZBiomes >> (16u + 4u * k)) & 15u;
        if (entry < 4u) outWeights0[entry] += weights[k];
        else outWeights1[entry - 4u] += weights[k];
    }
    outInstance = gl_InstanceIndex;
    gl_Position = pc.frame.v.viewProjection * vec4(p.position, 1.0);
}
