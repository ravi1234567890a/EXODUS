// Structures shared by C++ and GLSL. Scalar layout: members are packed exactly as written.
#ifndef EXO_SHARED_SCENE_H
#define EXO_SHARED_SCENE_H

#ifdef __cplusplus
#include "core/types.h"
namespace exo::shader {
using uint = u32;
using uint64 = u64;
#define EXO_ADDRESS(Type) uint64
#else
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference2 : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#define uint64 uint64_t
#define EXO_ADDRESS(Type) Type##Buffer
#endif

const uint NO_TEXTURE = 0xFFFFFFFFu;

// Positions seen by shaders are relative to the camera, with world axes.
struct Vertex {
    vec3 position; // mesh space, metres
    uint normal;   // octahedral, 2x snorm16
    vec2 uv;
    uint tangent; // octahedral, 2x snorm16; the lowest bit of the first half is the bitangent sign
    uint color;   // rgba8, free for the mesh's owner (e.g. biome weights)
};

struct Mesh {
    vec4 boundingSphere; // mesh space centre, radius
    uint firstIndex;
    uint indexCount;
    uint firstVertex;
    uint pad;
};

struct Material {
    vec3 baseColor;
    float roughness;
    vec3 emissive; // cd/m^2
    float metallic;
    uint baseColorTexture;
    uint normalTexture;
    uint ormTexture;
    float uvScale; // repeats per uv unit
};

struct Instance {
    vec4 row0, row1, row2; // mesh to camera-relative space, row major
    uint mesh;
    uint material;
    uint entity; // for picking; 0 for none
    float maxScale;
};

struct DrawCommand { // VkDrawIndexedIndirectCommand
    uint indexCount;
    uint instanceCount;
    uint firstIndex;
    int vertexOffset;
    uint firstInstance;
};

struct LineVertex {
    vec3 position;
    uint color; // rgba8
};

struct FrameData {
    mat4 viewProjection; // rotation only: the camera sits at the origin
    mat4 inverseViewProjection;
    vec4 frustum[5]; // left, right, bottom, top, near; the far plane is at infinity. Normals point inwards.
    vec3 sunDirection; // towards the sun
    float exposure;    // multiplies luminance
    vec3 sunIlluminance; // lux
    float time;
    vec3 ambientLuminance; // cd/m^2, uniform: a stand-in until the atmosphere supplies sky light
    uint frameIndex;
    vec2 renderSize;
    uint debugView;
    uint pad;
};

#ifdef __cplusplus
} // namespace exo::shader
#else
layout(buffer_reference, scalar) readonly buffer VertexBuffer { Vertex v[]; };
layout(buffer_reference, scalar) readonly buffer MeshBuffer { Mesh v[]; };
layout(buffer_reference, scalar) readonly buffer MaterialBuffer { Material v[]; };
layout(buffer_reference, scalar) readonly buffer InstanceBuffer { Instance v[]; };
layout(buffer_reference, scalar) readonly buffer LineVertexBuffer { LineVertex v[]; };
layout(buffer_reference, scalar) readonly buffer FrameDataBuffer { FrameData v; };
layout(buffer_reference, scalar) writeonly buffer DrawCommandBuffer { DrawCommand v[]; };
layout(buffer_reference, scalar) buffer CountBuffer { uint v; };
#endif

// --- push constants ---
#ifdef __cplusplus
namespace exo::shader {
#endif

struct ScenePush {
    EXO_ADDRESS(FrameData) frame;
    EXO_ADDRESS(Vertex) vertices;
    EXO_ADDRESS(Mesh) meshes;
    EXO_ADDRESS(Material) materials;
    EXO_ADDRESS(Instance) instances;
};

struct CullPush {
    EXO_ADDRESS(FrameData) frame;
    EXO_ADDRESS(Mesh) meshes;
    EXO_ADDRESS(Instance) instances;
    EXO_ADDRESS(DrawCommand) draws;
    EXO_ADDRESS(Count) count;
    uint instanceCount;
    uint cullingEnabled;
};

struct TonemapPush {
    EXO_ADDRESS(FrameData) frame;
    uint hdr;    // sampled
    uint result; // storage
};

struct LinePush {
    EXO_ADDRESS(FrameData) frame;
    EXO_ADDRESS(LineVertex) vertices;
};

#ifdef __cplusplus
} // namespace exo::shader
#endif
#undef EXO_ADDRESS
#endif
