#version 460
// Cut-out and two-sided meshes seen from the sun.
#extension GL_GOOGLE_include_directive : require
#include "shared/scene.h"
#include "wind.glsl"

layout(push_constant, scalar) uniform Push { ScenePush pc; };

layout(location = 0) out vec2 outUv;
layout(location = 1) flat out uint outMaterial;

void main() {
    Vertex v = pc.vertices.v[gl_VertexIndex];
    Instance i = pc.instances.v[gl_InstanceIndex];
    vec4 p = vec4(v.position, 1.0);
    p = vec4(dot(i.row0, p), dot(i.row1, p), dot(i.row2, p), 1.0);
    p.xyz += windSway(pc.frame.v, pc.materials.v[i.material], i, v.position, p.xyz);
    outUv = v.uv;
    outMaterial = i.material;
    ShadowCascade c = pc.frame.v.cascades[pc.cascade];
    gl_Position = vec4(dot(c.row0, p), dot(c.row1, p), dot(c.row2, p), 1.0);
}
