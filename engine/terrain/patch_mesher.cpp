#include "terrain/patch_mesher.h"

#include "core/assert.h"

#include <algorithm>
#include <cmath>

namespace exo::terrain {
namespace {

constexpr f64 kHalfPi = 1.5707963267948966; // a cube face spans a quarter turn
constexpr f64 kSkirtDepth = 0.02;           // of the vertex spacing

struct Point {
    dvec3 position, normal;
};

Point surfacePoint(const PlanetDesc& planet, const dvec3& direction, const SurfaceSample& s) {
    return {direction * (planet.radius + s.elevation), surfaceNormal(planet, direction, s)};
}

// The parent's cells are twice as large and split along the same diagonal, from (0, 0) to (1, 1). These are the two
// parent vertices whose midpoint a grid point is; both are the point itself where a parent vertex exists.
struct Ends {
    u32 i0, j0, i1, j1;
};
Ends parentEnds(u32 i, u32 j) {
    const u32 oi = i & 1, oj = j & 1;
    return {i - oi, j - oj, i + oi, j + oj};
}

void packBiomes(const SurfaceSample& s, TerrainVertex& v) {
    int sum = 0;
    for (int k = 0; k < 4; ++k) {
        v.biomes[k] = s.biomes[k];
        v.weights[k] = static_cast<u8>(std::clamp(s.weights[k], 0.0f, 1.0f) * 255.0f);
        sum += v.weights[k];
    }
    v.weights[0] = static_cast<u8>(std::clamp(v.weights[0] + 255 - sum, 0, 255)); // rounding goes to the strongest
}

} // namespace

uvec2 gridPoint(u32 vertex, u32 cells) {
    const u32 side = cells + 1, grid = gridVertexCount(cells);
    if (vertex < grid) return {vertex % side, vertex / side};
    const u32 edge = (vertex - grid) / side, k = (vertex - grid) % side;
    switch (edge) {
    case 0: return {0, k};
    case 1: return {cells, k};
    case 2: return {k, 0};
    default: return {k, cells};
    }
}

std::vector<u32> patchIndices(u32 cells) {
    const u32 side = cells + 1;
    std::vector<u32> out;
    out.reserve(size_t{6} * cells * cells + size_t{24} * cells);
    for (u32 j = 0; j < cells; ++j)
        for (u32 i = 0; i < cells; ++i) {
            const u32 a = j * side + i, b = a + 1, c = a + side + 1, d = a + side;
            out.insert(out.end(), {a, b, c, a, c, d});
        }
    for (u32 edge = 0; edge < 4; ++edge)
        for (u32 k = 0; k < cells; ++k) {
            const u32 low0 = gridVertexCount(cells) + edge * side + k, low1 = low0 + 1;
            const uvec2 p0 = gridPoint(low0, cells), p1 = gridPoint(low1, cells);
            u32 top0 = p0.y * side + p0.x, top1 = p1.y * side + p1.x;
            u32 l0 = low0, l1 = low1;
            // Walk each edge with the patch on the left, so that skirts face outwards.
            if (edge == 0 || edge == 3) std::swap(top0, top1), std::swap(l0, l1);
            out.insert(out.end(), {top0, l0, l1, top0, l1, top1});
        }
    return out;
}

f64 vertexSpacing(const PlanetDesc& planet, u32 cells, u32 level) {
    return planet.radius * kHalfPi / static_cast<f64>(u64{cells} << level);
}

f64 levelWavelength(const PlanetDesc& planet, u32 cells, u32 level) {
    return 2.0 * vertexSpacing(planet, cells, level);
}

std::vector<f64> estimateLevelErrors(const PlanetSurface& surface, const MeshSettings& settings, u32 maxLevel,
                                     f64 quantile, u32 samples) {
    EXO_ASSERT(maxLevel <= PatchId::kMaxLevel && settings.cells >= 2 && settings.cells % 2 == 0);
    EXO_ASSERT(quantile > 0 && quantile <= 1 && samples > 0);
    const PlanetDesc& planet = surface.desc();
    const u32 n = settings.cells;
    std::vector<f64> errors(maxLevel + 1, 0.0), distances(samples);
    for (u32 level = 0; level <= maxLevel; ++level) {
        const f64 wavelength = levelWavelength(planet, n, level);
        Random random(Seed{level}.child("terrain level errors"));
        for (f64& distance : distances) {
            const u32 patches = 1u << level;
            const PatchId id{static_cast<u8>(random.below(6)), static_cast<u8>(level), random.below(patches),
                             random.below(patches)};
            // Middle of a cell's side or diagonal, where the flat mesh strays furthest from a curved surface.
            const u32 middle = random.below(3);
            const Ends e = parentEnds(2 * random.below(n) + (middle != 1), 2 * random.below(n) + (middle != 0));
            const auto at = [&](u32 i, u32 j) {
                const dvec3 d = patchDirection(id, i, j, 2 * n);
                return d * (planet.radius + surface.elevation(d, wavelength));
            };
            const dvec3 mesh = 0.5 * (at(e.i0, e.j0) + at(e.i1, e.j1));
            const f64 length = glm::length(mesh);
            distance = std::abs(length - planet.radius - surface.elevation(mesh / length, 0.0));
        }
        const auto rank = static_cast<size_t>(std::ceil(quantile * samples)) - 1;
        std::nth_element(distances.begin(), distances.begin() + static_cast<std::ptrdiff_t>(rank), distances.end());
        errors[level] = distances[rank];
    }
    for (u32 level = maxLevel; level-- > 0;) errors[level] = std::max(errors[level], errors[level + 1]);
    return errors;
}

PatchMesher::PatchMesher(const PlanetSurface& surface, const MeshSettings& settings, std::vector<f64> levelErrors)
    : m_surface(surface), m_settings(settings), m_errors(std::move(levelErrors)) {
    EXO_ASSERT(settings.cells >= 4 && settings.cells % 2 == 0);
}

std::unique_ptr<TerrainPatch> PatchMesher::build(const PatchId& id, u32 version, const CancelToken& cancel) const {
    EXO_ASSERT(id.level < m_errors.size(), "level {} has no error estimate", id.level);
    const PlanetDesc& planet = m_surface.desc();
    const u32 n = m_settings.cells, side = n + 1;
    const f64 wavelength = levelWavelength(planet, n, id.level);

    auto patch = std::make_unique<TerrainPatch>();
    patch->id = id;
    patch->version = version;
    patch->geometricError = m_errors[id.level];
    patch->vertices.resize(patchVertexCount(n));

    std::vector<Point> own(gridVertexCount(n)), parent(gridVertexCount(n));
    for (u32 j = 0; j < side; ++j) {
        if (cancel.cancelled()) return nullptr;
        for (u32 i = 0; i < side; ++i) {
            const u32 at = j * side + i;
            const dvec3 direction = patchDirection(id, i, j, n);
            const SurfaceSample s = m_surface.sample(direction, wavelength);
            own[at] = surfacePoint(planet, direction, s);
            TerrainVertex& v = patch->vertices[at];
            v.elevation = static_cast<f32>(s.elevation);
            packBiomes(s, v);
            if (id.level > 0 && i % 2 == 0 && j % 2 == 0) // exactly what the parent has at this vertex
                parent[at] = surfacePoint(planet, direction, m_surface.sample(direction, 2.0 * wavelength));
        }
    }

    patch->origin = own[(n / 2) * side + n / 2].position;
    patch->minElevation = patch->maxElevation = patch->vertices[0].elevation;
    for (u32 j = 0; j < side; ++j)
        for (u32 i = 0; i < side; ++i) {
            const u32 at = j * side + i;
            TerrainVertex& v = patch->vertices[at];
            v.position = vec3(own[at].position - patch->origin);
            v.normal = vec3(own[at].normal);
            v.morphOffset = vec3(0);
            v.morphNormal = v.normal;
            if (id.level > 0) {
                const Ends e = parentEnds(i, j);
                const Point &a = parent[e.j0 * side + e.i0], &b = parent[e.j1 * side + e.i1];
                v.morphOffset = vec3(0.5 * (a.position + b.position) - own[at].position);
                v.morphNormal = vec3(glm::normalize(a.normal + b.normal));
            }
            patch->minElevation = std::min(patch->minElevation, v.elevation);
            patch->maxElevation = std::max(patch->maxElevation, v.elevation);
        }

    const f64 skirt = kSkirtDepth * vertexSpacing(planet, n, id.level);
    for (u32 k = gridVertexCount(n); k < patchVertexCount(n); ++k) {
        const uvec2 p = gridPoint(k, n);
        TerrainVertex& v = patch->vertices[k];
        v = patch->vertices[p.y * side + p.x];
        v.position -= vec3(glm::normalize(own[p.y * side + p.x].position) * skirt);
    }
    for (const TerrainVertex& v : patch->vertices)
        patch->boundingRadius = std::max(
            {patch->boundingRadius, f64{glm::length(v.position)}, f64{glm::length(v.position + v.morphOffset)}});
    return patch;
}

} // namespace exo::terrain
