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

// Which of the nine blend limits a vertex uses; the same choice as terrain::morphFactor and terrain::gridPoint.
uint morphLimitIndex(uint vertex, uint cells) {
    uint side = cells + 1u, grid = side * side;
    uvec2 p;
    if (vertex < grid) {
        p = uvec2(vertex % side, vertex / side);
    } else { // skirt
        uint edge = (vertex - grid) / side, k = (vertex - grid) % side;
        p = edge == 0u ? uvec2(0u, k) : edge == 1u ? uvec2(cells, k) : edge == 2u ? uvec2(k, 0u) : uvec2(k, cells);
    }
    bool maxS = p.x == cells, maxT = p.y == cells;
    bool onS = p.x == 0u || maxS, onT = p.y == 0u || maxT;
    if (onS && onT) return 5u + (maxS ? 1u : 0u) + (maxT ? 2u : 0u);
    if (onS) return maxS ? 2u : 1u;
    if (onT) return maxT ? 4u : 3u;
    return 0u;
}

// Port of terrain::morphFactor. All patches that share a vertex must compute the same value here, or gaps open.
float morphFactor(TerrainView view, TerrainInstance t, uint vertex, float cameraDistance, float elevation) {
    float dh = view.cameraElevation - elevation;
    float scale = view.lodScale / (view.planetRadius + elevation);
    float squared = max((cameraDistance - dh) * (cameraDistance + dh) * scale, 0.0);
    float lodDistance = max(sqrt(squared), view.clearance);
    uint which = morphLimitIndex(vertex, view.cells);
    vec4 pairs = unpackUnorm4x8(t.morphLimits[which / 2u]);
    vec2 limits = (which & 1u) == 0u ? pairs.xy : pairs.zw;
    return clamp((lodDistance - t.morphStart) / max(t.morphEnd - t.morphStart, 1e-6), limits.x, limits.y);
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
