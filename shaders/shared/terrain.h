// Structures shared by C++ and GLSL for drawing planet terrain. Scalar layout, like scene.h.
#ifndef EXO_SHARED_TERRAIN_H
#define EXO_SHARED_TERRAIN_H
#include "shared/scene.h"

#ifdef __cplusplus
namespace exo::shader {
#define EXO_ADDRESS(Type) uint64
#else
#define EXO_ADDRESS(Type) Type##Buffer
#endif

const uint TERRAIN_PALETTE = 8u; // biomes that one patch can mix

// 28 bytes, packed by packTerrainPatch and unpacked by terrain_vertex.glsl. Directions are in planet axes. Positions
// have 16 bits per axis over the patch's bounding radius: about 1/700 of the vertex spacing with 64 cells, a small part
// of what the skirts cover.
struct TerrainGpuVertex {
    uint positionXY;         // 2x snorm16
    uint positionZElevation; // snorm16, unorm16
    uint normal;             // octahedral
    uint morphXY;            // 2x snorm16
    uint morphZBiomes;       // snorm16, then four 4-bit indices into the patch's palette
    uint morphNormal;        // octahedral
    uint weights;            // 4x unorm8, for the four biomes
};

#ifndef __cplusplus
layout(buffer_reference, scalar) readonly buffer TerrainGpuVertexBuffer { TerrainGpuVertex v[]; };
#endif

struct TerrainInstance { // beside the patch's Instance, at the same index
    EXO_ADDRESS(TerrainGpuVertex) vertices;
    vec3 origin;        // metres, planet axes; good enough for directions only
    float morphStart;   // metres of LOD distance
    vec3 textureOrigin; // origin modulo kTextureWrap, which keeps texture coordinates precise
    float morphEnd;
    float positionScale; // metres for a stored 1
    float morphScale;
    float elevationMin; // metres
    float elevationRange;
    uint morphLimits[5]; // nine pairs of unorm8 (lowest, highest blend): interior, 4 edges, 4 corners
    uint palette[TERRAIN_PALETTE]; // biome indices
    uint pad; // C++ rounds the size up to the address's alignment; scalar layout inside other structures does not
};

struct TerrainBiome {
    uint flatMaterial, steepMaterial;
    float slopeStart, slopeEnd; // 1 - cos(angle from horizontal): where flat turns into steep
};

#ifndef __cplusplus
layout(buffer_reference, scalar) readonly buffer TerrainInstanceBuffer { TerrainInstance v[]; };
layout(buffer_reference, scalar) readonly buffer TerrainBiomeBuffer { TerrainBiome v[]; };
#endif

struct TerrainView {
    EXO_ADDRESS(Instance) instances;
    EXO_ADDRESS(TerrainInstance) terrain;
    EXO_ADDRESS(TerrainBiome) biomes;
    EXO_ADDRESS(Material) materials;
    // terrain::MorphFrame, prepared for single precision.
    float cameraElevation; // metres
    float planetRadius;
    float lodScale; // lodRadius^2 / cameraRadius
    float clearance;
    uint cells; // quads along a patch's side
    uint pad;
};

#ifndef __cplusplus
layout(buffer_reference, scalar) readonly buffer TerrainViewBuffer { TerrainView v; };
#endif

struct TerrainPush {
    EXO_ADDRESS(FrameData) frame;
    EXO_ADDRESS(TerrainView) view;
    uint cascade; // shadow passes only
};

#ifdef __cplusplus
} // namespace exo::shader
#endif
#undef EXO_ADDRESS
#endif
