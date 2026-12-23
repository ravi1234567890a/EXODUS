// Structures shared by C++ and GLSL for drawing the ocean. Scalar layout, like scene.h.
#ifndef EXO_SHARED_WATER_DRAW_H
#define EXO_SHARED_WATER_DRAW_H
#include "shared/water.h"

#ifdef __cplusplus
namespace exo::shader {
#define EXO_ADDRESS(Type) uint64
#else
#define EXO_ADDRESS(Type) Type##Buffer
#endif

struct WaterGpuVertex { // terrain::WaterVertex, as it is
    vec3 position, morphOffset, parentStep;
    float depth;
    vec2 parentDepths;
};

#ifndef __cplusplus
layout(buffer_reference, scalar) readonly buffer WaterGpuVertexBuffer { WaterGpuVertex v[]; };
#endif

struct WaterInstance {
    vec4 row0, row1, row2; // planet axes relative to the patch origin, to camera-relative world axes
    EXO_ADDRESS(WaterGpuVertex) vertices;
    vec3 wrappedOrigin; // origin modulo WATER_PERIOD, for the waves' phase
    float spacing;      // metres between vertices
    vec3 origin;        // planet axes, for directions only
    float morphStart, morphEnd;
    uint morphLimits[5]; // as in TerrainInstance
};

#ifndef __cplusplus
layout(buffer_reference, scalar) readonly buffer WaterInstanceBuffer { WaterInstance v[]; };
#endif

struct WaterView {
    EXO_ADDRESS(WaterInstance) instances;
    EXO_ADDRESS(WaterWaves) waves;
    float cameraElevation; // metres, like the rest of terrain::MorphFrame
    float planetRadius;
    float lodScale;
    float clearance;
    float seaLevel; // metres relative to planetRadius
    uint cells;
};

#ifndef __cplusplus
layout(buffer_reference, scalar) readonly buffer WaterViewBuffer { WaterView v; };
#endif

struct WaterPush {
    EXO_ADDRESS(FrameData) frame;
    EXO_ADDRESS(WaterView) view;
};

#ifdef __cplusplus
} // namespace exo::shader
#endif
#undef EXO_ADDRESS
#endif
