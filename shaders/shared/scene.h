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
    uint heightTexture; // 0..1, for blending between terrain materials
    float heightMetres; // what 0..1 spans
    float terrainScale; // repeats per metre on terrain: 1 / tile size, rounded so that kTextureWrap is a multiple
    float alphaCutoff;  // meshes: base colour alpha below this is cut out; 0 is opaque
    uint twoSided;      // meshes: also lit and drawn from behind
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

const uint SHADOW_CASCADES = 4u;

// One orthographic view from the sun. Rows take a camera-relative position to x, y in [-1, 1] and to depth, where 1
// is nearest to the sun.
struct ShadowCascade {
    vec4 row0, row1, row2;
    vec4 planes[5]; // left, right, bottom, top, far; nothing is cut off towards the sun
    float texelMetres;
};

// Air around a planet. Coefficients are per metre at the ground.
struct Atmosphere {
    vec3 center;        // camera-relative
    float bottomRadius; // metres; 0 when there is no atmosphere
    vec3 rayleighScattering;
    float rayleighScaleHeight; // metres
    float mieScattering;
    float mieAbsorption;
    float mieScaleHeight;
    float miePhaseG;
    vec3 ozoneAbsorption; // at the ozone layer's middle
    float ozoneHeight;    // metres above the ground
    float ozoneHalfWidth;
    float topRadius;
    float groundAlbedo; // light the ground returns to the air
};

// A layer of clouds around the planet of the atmosphere.
struct Clouds {
    float bottomRadius; // metres from the planet's centre; 0 when there are none
    float topRadius;
    float coverage;   // 0..1, roughly how much of the sky is covered
    float extinction; // per metre in the thick of a cloud
    vec3 drift;       // metres the clouds have moved
    uint dither;      // changes every frame while anti-aliasing blends frames, else 0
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
    uint shadowAtlas; // sampled; NO_TEXTURE when shadows are off. The cascades are its quarters.
    vec3 planetCenter; // camera-relative
    float planetRadius; // metres, of the sphere that hides the sun; 0 when there is no planet
    float sunAngularRadius; // radians
    ShadowCascade cascades[SHADOW_CASCADES];
    Atmosphere atmosphere;
    uint transmittanceLut, multiScatteringLut, skyLightLut; // sampled
    // For anti-aliasing. `viewProjection` above is shifted by a fraction of a pixel that changes every frame.
    mat4 previousViewProjection; // of the last frame, not shifted
    vec3 cameraMoved;            // metres since the last frame
    vec2 jitter;                 // the shift, in texture coordinates
    Clouds clouds;
    float lamp;  // candela of a lamp carried at the camera; 0 when it is off
    uint stars;  // nonzero to draw stars where the sky is black without air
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
layout(buffer_reference, scalar) readonly buffer PlanesBuffer { vec4 v[5]; };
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
    uint cascade; // shadow passes only
};

struct CullPush {
    EXO_ADDRESS(Planes) planes; // five, inward-facing
    EXO_ADDRESS(Mesh) meshes;
    EXO_ADDRESS(Instance) instances;
    EXO_ADDRESS(DrawCommand) draws;
    EXO_ADDRESS(Count) count;
    uint instanceCount;
    uint cullingEnabled;
    float minRadius; // metres; smaller objects are dropped, e.g. those below a shadow texel
    uint firstInstance; // the instances tested are this one and the `instanceCount` - 1 after it
};

struct TonemapPush {
    EXO_ADDRESS(FrameData) frame;
    uint hdr;    // sampled
    uint result; // storage
    vec3 tint;   // the grade, see render::ColorGrade
    float saturation;
    float shadowLift;
};

struct AtmosphereLutPush {
    EXO_ADDRESS(FrameData) frame;
    uint result; // storage
};

struct AtmospherePush {
    EXO_ADDRESS(FrameData) frame;
    uint scene;  // sampled: the lit surfaces
    uint depth;  // sampled
    uint result; // storage
    uint clouds;    // sampled, half size; NO_TEXTURE when there are none
    uint occlusion; // sampled, half size; NO_TEXTURE when it is off
};

struct OcclusionPush {
    EXO_ADDRESS(FrameData) frame;
    uint depth;   // sampled, full size
    uint result;  // storage, half size: the share of the sky's light that arrives
    float radius; // metres
    uint dither;  // changes every frame while anti-aliasing blends frames, else 0
};

struct CloudPush {
    EXO_ADDRESS(FrameData) frame;
    uint depth;  // sampled, full size
    uint result; // storage, half size: light towards the camera, and how much of what is behind gets through
};

struct AntiAliasPush {
    EXO_ADDRESS(FrameData) frame;
    uint scene;        // sampled: this frame
    uint depth;        // sampled
    uint history;      // sampled: the last result; NO_TEXTURE when there is none
    uint result;       // storage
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
