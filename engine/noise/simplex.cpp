#include "noise/simplex.h"

#include <algorithm>
#include <cmath>

namespace exo::noise {
namespace {

constexpr f64 kSkew = 1.0 / 3.0;
constexpr f64 kUnskew = 1.0 / 6.0;

inline i64 floorToInt(f64 v) {
    const auto i = static_cast<i64>(v);
    return i - static_cast<i64>(v < static_cast<f64>(i));
}

struct Cell {
    dvec3 d0{0.0};           // from the first corner to the point
    i32 i = 0, j = 0, k = 0; // lattice coordinates of the first corner
};

inline Cell locate(const dvec3& p) {
    const f64 s = (p.x + p.y + p.z) * kSkew;
    const i64 i = floorToInt(p.x + s), j = floorToInt(p.y + s), k = floorToInt(p.z + s);
    const f64 u = static_cast<f64>(i + j + k) * kUnskew;
    Cell c;
    c.d0.x = p.x - (static_cast<f64>(i) - u);
    c.d0.y = p.y - (static_cast<f64>(j) - u);
    c.d0.z = p.z - (static_cast<f64>(k) - u);
    c.i = static_cast<i32>(i);
    c.j = static_cast<i32>(j);
    c.k = static_cast<i32>(k);
    return c;
}

// Unit gradient from two hash words by octahedral mapping. The set of directions is symmetric under the cube group, so
// no axis is favoured, and there is no table to repeat.
inline dvec3 gradientFromHash(const Hash2& h) {
    f64 x = static_cast<f64>(static_cast<i32>(h.a)) * 0x1p-31;
    f64 y = static_cast<f64>(static_cast<i32>(h.b)) * 0x1p-31;
    const f64 ax = std::fabs(x), ay = std::fabs(y);
    const f64 z = (1.0 - ax) - ay;
    if (z < 0.0) {
        x = std::copysign(1.0 - ay, x);
        y = std::copysign(1.0 - ax, y);
    }
    // 1 / sqrt(q) for q in [1/3, 1], by a fitted parabola and one Newton step. It is at most 0.03 % short and never
    // long, so |noise| <= 1 still holds. A real division and square root were the slowest part of the noise.
    const f64 q = (x * x + y * y) + z * z;
    const f64 y0 = kRootC0 + q * (kRootC1 + q * kRootC2);
    const f64 inverse = y0 * (1.5 - (0.5 * q) * (y0 * y0));
    return {x * inverse, y * inverse, z * inverse};
}

inline void addCorner(Jet& sum, const dvec3& d, const Hash2& h) {
    const dvec3 g = gradientFromHash(h);
    const f64 t = std::max(0.5 - ((d.x * d.x + d.y * d.y) + d.z * d.z), 0.0);
    const f64 t2 = t * t, t4 = t2 * t2;
    const f64 along = (g.x * d.x + g.y * d.y) + g.z * d.z;
    const f64 pull = ((t2 * t) * along) * -8.0;
    sum.value += t4 * along;
    sum.gradient += g * t4 + d * pull;
}

} // namespace

dvec3 cornerGradient(const LatticeSeed& seed, i32 x, i32 y, i32 z) { return gradientFromHash(hashCell(seed, x, y, z)); }

Jet simplex3(const dvec3& p, const LatticeSeed& seed) {
    const Cell c = locate(p);
    // Rank the coordinates to find which of the six tetrahedra holds p.
    const i32 xy = c.d0.x >= c.d0.y, yz = c.d0.y >= c.d0.z, zx = c.d0.z >= c.d0.x;
    const i32 x1 = xy & (1 - zx), y1 = yz & (1 - xy), z1 = zx & (1 - yz);
    const i32 x2 = xy | (1 - zx), y2 = yz | (1 - xy), z2 = zx | (1 - yz);
    Jet n;
    addCorner(n, c.d0, hashCell(seed, c.i, c.j, c.k));
    addCorner(n, (c.d0 - dvec3(x1, y1, z1)) + kUnskew, hashCell(seed, c.i + x1, c.j + y1, c.k + z1));
    addCorner(n, (c.d0 - dvec3(x2, y2, z2)) + 2.0 * kUnskew, hashCell(seed, c.i + x2, c.j + y2, c.k + z2));
    addCorner(n, (c.d0 - 1.0) + 0.5, hashCell(seed, c.i + 1, c.j + 1, c.k + 1));
    return n * kSimplexScale;
}

Jet simplex3(const dvec3& p, Seed seed) { return simplex3(p, prepareSeed(seed)); }

LatticePoint toLattice(const dvec3& p) {
    const Cell c = locate(p);
    return {glm::ivec3(c.i, c.j, c.k), vec3(c.d0)};
}

} // namespace exo::noise
