#version 460
// Meshes seen from the sun, for one shadow cascade.
#extension GL_GOOGLE_include_directive : require
#include "shared/scene.h"

layout(push_constant, scalar) uniform Push { ScenePush pc; };

void main() {
    vec4 p = vec4(pc.vertices.v[gl_VertexIndex].position, 1.0);
    Instance i = pc.instances.v[gl_InstanceIndex];
    p = vec4(dot(i.row0, p), dot(i.row1, p), dot(i.row2, p), 1.0);
    ShadowCascade c = pc.frame.v.cascades[pc.cascade];
    gl_Position = vec4(dot(c.row0, p), dot(c.row1, p), dot(c.row2, p), 1.0);
}
