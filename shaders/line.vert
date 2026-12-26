#version 460
#extension GL_GOOGLE_include_directive : require
#include "shared/scene.h"

layout(push_constant, scalar) uniform Push { LinePush pc; };
layout(location = 0) out vec4 outColor;

void main() {
    LineVertex v = pc.vertices.v[gl_VertexIndex];
    vec4 c = unpackUnorm4x8(v.color);
    outColor = vec4(c.rgb / pc.frame.v.exposure, c.a);
    gl_Position = pc.frame.v.viewProjection * vec4(v.position, 1.0);
    // Lines are drawn after anti-aliasing, so they take no part in its sub-pixel shift.
    gl_Position.xy -= pc.frame.v.jitter * vec2(2.0, -2.0) * gl_Position.w;
}
