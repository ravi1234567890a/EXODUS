#version 460
#extension GL_GOOGLE_include_directive : require
#include "shared/water_draw.h"
#include "common.glsl"
#include "lod_morph.glsl"
#include "water_waves.glsl"

layout(push_constant, scalar) uniform Push { WaterPush pc; };

layout(location = 0) out vec3 outPosition; // camera-relative, on the waves
layout(location = 1) out vec3 outWrapped;  // the point on the flat sea, planet axes modulo WATER_PERIOD
layout(location = 2) out vec3 outUp;       // planet axes
layout(location = 3) out float outDepth;
layout(location = 4) flat out uint outInstance;
layout(location = 5) out float outWaveDepth;

void main() {
    WaterView view = pc.view.v;
    WaterInstance t = view.instances.v[gl_InstanceIndex];
    WaterGpuVertex v = t.vertices.v[gl_VertexIndex];
    mat3 rows = mat3(t.row0.xyz, t.row1.xyz, t.row2.xyz); // used as rows: vector times matrix
    vec3 offset = vec3(t.row0.w, t.row1.w, t.row2.w);
    uint which = morphLimitIndex(gl_VertexIndex, view.cells);
    float lodDistance = morphDistance(view.cameraElevation, view.planetRadius, view.lodScale, view.clearance,
                                      length(v.position * rows + offset), v.level);
    float morph = morphBlend(t.morphLimits[which / 2u], which, lodDistance, t.morphStart, t.morphEnd);
    WaterWavesBuffer waves = view.waves;
    WaterSurfacePoint p = waterVertex(waves, t.wrappedOrigin, t.origin, v.position, v.morphOffset, v.parentStep,
                                      v.waveDepth, v.parentWaveDepths, t.spacing, morph);
    outPosition = p.offset * rows + offset;
    vec3 flatPoint = v.position + morph * v.morphOffset;
    outWrapped = t.wrappedOrigin + flatPoint;
    outUp = normalize(t.origin + flatPoint);
    // Colour takes the real depth. Blending it by the change in waveDepth gives the parent's depth on the sea, where the
    // two are the same; on inland water, where waveDepth is capped, the colour follows the vertex's own depth.
    outDepth = v.depth + morph * (0.5 * (v.parentWaveDepths.x + v.parentWaveDepths.y) - v.waveDepth);
    outWaveDepth = mix(v.waveDepth, 0.5 * (v.parentWaveDepths.x + v.parentWaveDepths.y), morph);
    outInstance = gl_InstanceIndex;
    gl_Position = pc.frame.v.viewProjection * vec4(outPosition, 1.0);
}
