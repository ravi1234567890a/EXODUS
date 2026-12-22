#include "world/patch.h"

#include <algorithm>
#include <cmath>

namespace exo {
namespace {

// Quadratic projection (as in Google's S2): cells across a face differ in area by about 2:1, against 5:1 for a plain
// cube projection, without the tangent function, whose result varies between C libraries.
f64 warp(f64 s) { return s >= 0.5 ? (4.0 * s * s - 1.0) / 3.0 : (1.0 - 4.0 * (1.0 - s) * (1.0 - s)) / 3.0; }
f64 unwarp(f64 u) { return u >= 0.0 ? 0.5 * std::sqrt(1.0 + 3.0 * u) : 1.0 - 0.5 * std::sqrt(1.0 - 3.0 * u); }

} // namespace

dvec3 faceToDirection(const FacePoint& p) {
    const f64 u = warp(p.s), v = warp(p.t);
    // Adding u*u + v*v first keeps the length identical when an edge is seen from the neighbouring face, where the
    // same three squares appear in another order.
    const f64 length = std::sqrt(1.0 + (u * u + v * v));
    const f64 n = 1.0 / length, a = u / length, b = v / length;
    const f64 na = 0.0 - a, nb = 0.0 - b; // not -a: that would give -0.0 on one face and +0.0 on the other
    switch (p.face) {
    case 0: return {n, b, na};
    case 1: return {-n, b, a};
    case 2: return {a, n, nb};
    case 3: return {a, -n, b};
    case 4: return {a, b, n};
    default: return {na, b, -n};
    }
}

FacePoint directionToFace(const dvec3& d) {
    const f64 ax = std::abs(d.x), ay = std::abs(d.y), az = std::abs(d.z);
    u8 face;
    f64 u, v, n;
    if (ax >= ay && ax >= az) {
        face = d.x >= 0 ? 0 : 1;
        n = ax, u = d.x >= 0 ? -d.z : d.z, v = d.y;
    } else if (ay >= az) {
        face = d.y >= 0 ? 2 : 3;
        n = ay, u = d.x, v = d.y >= 0 ? -d.z : d.z;
    } else {
        face = d.z >= 0 ? 4 : 5;
        n = az, u = d.z >= 0 ? d.x : -d.x, v = d.y;
    }
    return {face, std::clamp(unwarp(u / n), 0.0, 1.0), std::clamp(unwarp(v / n), 0.0, 1.0)};
}

dvec3 patchDirection(const PatchId& id, u32 i, u32 j, u32 n) {
    // One division of exact integers: a point shared by two levels is the same rational number in both, and IEEE
    // division rounds equal values equally.
    const f64 cells = static_cast<f64>(u64{n} << id.level);
    return faceToDirection({id.face, static_cast<f64>(u64{id.x} * n + i) / cells,
                            static_cast<f64>(u64{id.y} * n + j) / cells});
}

} // namespace exo
