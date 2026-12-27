#version 460
#extension GL_GOOGLE_include_directive : require
#include "shared/scene.h"
#include "wind.glsl"
#include "common.glsl"

layout(push_constant, scalar) uniform Push { ScenePush pc; };

layout(location = 0) out vec3 outPosition;
layout(location = 1) out vec3 outNormal;
layout(location = 2) out vec4 outTangent;
layout(location = 3) out vec2 outUv;
layout(location = 4) flat out uint outMaterial;

void main() {
    Vertex v = pc.vertices.v[gl_VertexIndex]; // includes the draw's vertex offset
    Instance i = pc.instances.v[gl_InstanceIndex];
    vec4 p = vec4(v.position, 1.0);
    outPosition = vec3(dot(i.row0, p), dot(i.row1, p), dot(i.row2, p));
    outPosition += windSway(pc.frame.v, pc.materials.v[i.material], i, v.position, outPosition);
    mat3 m = transpose(mat3(i.row0.xyz, i.row1.xyz, i.row2.xyz));
    // Cofactor matrix: correct normals under non-uniform scale, up to length.
    mat3 cofactor = mat3(cross(m[1], m[2]), cross(m[2], m[0]), cross(m[0], m[1]));
    outNormal = cofactor * decodeOctahedral(v.normal);
    outTangent = vec4(m * decodeOctahedral(v.tangent), (v.tangent & 1u) != 0u ? -1.0 : 1.0);
    outUv = v.uv;
    outMaterial = i.material;
    gl_Position = pc.frame.v.viewProjection * vec4(outPosition, 1.0);
}
