#include "terrain/topology.h"

#include <algorithm>
#include <cmath>

namespace exo::terrain {
namespace {

using Cube = glm::i64vec3;

// Integer versions of faceToDirection and directionToFace: the cube spans [-n, n], with a along s and b along t.
Cube toCube(u8 face, i64 a, i64 b, i64 n) {
    switch (face) {
    case 0: return {n, b, -a};
    case 1: return {-n, b, a};
    case 2: return {a, n, -b};
    case 3: return {a, -n, b};
    case 4: return {a, b, n};
    default: return {-a, b, -n};
    }
}

struct FaceCell {
    u8 face;
    i64 a, b;
};
FaceCell fromCube(const Cube& c, i64 n) {
    if (c.x == n) return {0, -c.z, c.y};
    if (c.x == -n) return {1, c.z, c.y};
    if (c.y == n) return {2, c.x, -c.z};
    if (c.y == -n) return {3, c.x, c.z};
    if (c.z == n) return {4, c.x, c.y};
    return {5, -c.x, c.y};
}

} // namespace

std::optional<PatchId> neighbour(const PatchId& id, Step step) {
    const i64 n = i64{1} << id.level; // patches per face side; patch centres sit at odd coordinates
    i64 a = 2 * i64{id.x} + 1 - n + 2 * step.s;
    i64 b = 2 * i64{id.y} + 1 - n + 2 * step.t;
    const bool outS = a > n || a<-n, outT = b> n || b < -n;
    if (outS && outT) return std::nullopt;

    // One cell past an edge of the cube is one cell down the adjoining face.
    i64 depth = n;
    if (outS) a = std::clamp(a, -n, n), depth = n - 1;
    if (outT) b = std::clamp(b, -n, n), depth = n - 1;
    const FaceCell cell = fromCube(toCube(id.face, a, b, depth), n);
    return PatchId{cell.face, id.level, static_cast<u32>((cell.a + n - 1) / 2), static_cast<u32>((cell.b + n - 1) / 2)};
}

f64 maxPatchDiameter(u32 level) {
    // The mapping stretches a unit of s or t by at most 1.7321, near the middle of a half-face; times sqrt(2) for a
    // diagonal. tests/unit/terrain_topology_test.cpp checks the bound.
    return 1.7321 * 1.41422 / static_cast<f64>(u64{1} << level);
}

PatchOutline::PatchOutline(const PatchId& id)
    : m_corners{patchDirection(id, 0, 0, 1), patchDirection(id, 1, 0, 1), patchDirection(id, 1, 1, 1),
                patchDirection(id, 0, 1, 1)} {
    for (size_t k = 0; k < 4; ++k) m_inward[k] = glm::normalize(glm::cross(m_corners[k], m_corners[(k + 1) % 4]));
}

f64 PatchOutline::distance(const dvec3& direction) const {
    // Lines of constant s or t are great circles, so a patch is a convex spherical polygon.
    bool inside = true;
    f64 nearest = 2.0;
    for (size_t k = 0; k < 4; ++k) {
        const dvec3 &a = m_corners[k], &b = m_corners[(k + 1) % 4], &inward = m_inward[k];
        const f64 height = glm::dot(direction, inward);
        inside = inside && height >= 0.0;
        nearest = std::min(nearest, glm::distance(direction, a));
        const dvec3 onPlane = direction - inward * height;
        if (glm::dot(glm::cross(a, onPlane), inward) > 0.0 && glm::dot(glm::cross(onPlane, b), inward) > 0.0)
            nearest = std::min(nearest, glm::distance(direction, glm::normalize(onPlane)));
    }
    return inside ? 0.0 : nearest;
}

} // namespace exo::terrain
