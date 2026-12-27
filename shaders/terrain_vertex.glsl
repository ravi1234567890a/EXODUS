// Fetches a terrain vertex and moves it towards the parent patch's surface with distance. The shadow pass must use the
// same code as the main pass, or terrain would shadow itself. Include after shared/terrain.h and common.glsl.
#ifndef EXO_TERRAIN_VERTEX_GLSL
#define EXO_TERRAIN_VERTEX_GLSL

struct TerrainPoint {
    vec3 local;    // planet axes, relative to the patch origin
    vec3 normal;   // planet axes
    vec3 position; // camera-relative, world axes
};

vec3 toWorld(Instance i, vec3 v) { return vec3(dot(i.row0.xyz, v), dot(i.row1.xyz, v), dot(i.row2.xyz, v)); }

#include "lod_morph.glsl"

// Port of terrain::morphFactor. All patches that share a vertex must compute the same value here, or gaps open.
float morphFactor(TerrainView view, TerrainInstance t, uint vertex, float cameraDistance, float elevation) {
    uint which = morphLimitIndex(vertex, view.cells);
    float lodDistance = morphDistance(view.cameraElevation, view.planetRadius, view.lodScale, view.clearance,
                                      cameraDistance, elevation);
    return morphBlend(t.morphLimits[which / 2u], which, lodDistance, t.morphStart, t.morphEnd);
}

TerrainPoint fetchTerrain(TerrainView view, Instance i, TerrainInstance t, TerrainGpuVertex v, uint vertex) {
    vec3 offset = vec3(i.row0.w, i.row1.w, i.row2.w);
    vec3 local = vec3(unpackSnorm2x16(v.positionXY), unpackSnorm2x16(v.positionZElevation).x) * t.positionScale;
    float elevation = t.elevationMin + unpackUnorm2x16(v.positionZElevation).y * t.elevationRange;
    float morph = morphFactor(view, t, vertex, length(toWorld(i, local) + offset), elevation);
    TerrainPoint p;
    p.local = local + vec3(unpackSnorm2x16(v.morphXY), unpackSnorm2x16(v.morphZBiomes).x) * (t.morphScale * morph);
    p.normal = normalize(mix(decodeOctahedral(v.normal), decodeOctahedral(v.morphNormal), morph));
    p.position = toWorld(i, p.local) + offset;
    return p;
}

#endif
