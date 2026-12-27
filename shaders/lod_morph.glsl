// The parts of terrain::morphFactor that land and water share. All patches that share a vertex must compute the same
// value, or gaps open.
#ifndef EXO_LOD_MORPH_GLSL
#define EXO_LOD_MORPH_GLSL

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

float morphDistance(float cameraElevation, float planetRadius, float lodScale, float clearance, float cameraDistance,
                    float elevation) {
    float dh = cameraElevation - elevation;
    float scale = lodScale / (planetRadius + elevation);
    float squared = max((cameraDistance - dh) * (cameraDistance + dh) * scale, 0.0);
    return max(sqrt(squared), clearance);
}

// `pair` is the element of the packed limits that holds limit `which`.
float morphBlend(uint pair, uint which, float lodDistance, float start, float end) {
    vec4 pairs = unpackUnorm4x8(pair);
    vec2 limits = (which & 1u) == 0u ? pairs.xy : pairs.zw;
    return clamp((lodDistance - start) / max(end - start, 1e-6), limits.x, limits.y);
}

#endif
