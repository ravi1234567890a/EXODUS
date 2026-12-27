#version 460
// Terrain seen from the sun, for one shadow cascade.
#extension GL_GOOGLE_include_directive : require
#include "shared/terrain.h"
#include "common.glsl"
#include "terrain_vertex.glsl"

layout(push_constant, scalar) uniform Push { TerrainPush pc; };

void main() {
    TerrainInstance t = pc.view.v.terrain.v[gl_InstanceIndex];
    vec4 p = vec4(fetchTerrain(pc.view.v, pc.view.v.instances.v[gl_InstanceIndex], t, t.vertices.v[gl_VertexIndex],
                               gl_VertexIndex).position, 1.0);
    ShadowCascade c = pc.frame.v.cascades[pc.cascade];
    gl_Position = vec4(dot(c.row0, p), dot(c.row1, p), dot(c.row2, p), 1.0);
}
