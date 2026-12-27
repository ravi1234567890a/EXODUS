#include "terrain/patch_mesher.h"

#include "core/assert.h"

#include <algorithm>
#include <cmath>
#include <span>

namespace exo::terrain {
namespace {

constexpr f64 kHalfPi = 1.5707963267948966; // a cube face spans a quarter turn
constexpr f64 kSkirtSize = 0.02;            // of the vertex spacing, both down and outward

struct Point {
    dvec3 position, normal;
};

Point surfacePoint(const PlanetDesc& planet, const dvec3& direction, const SurfaceSample& s) {
    return {direction * (planet.radius + s.elevation), surfaceNormal(planet, direction, s)};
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
    std::vector<dvec3> ends(2 * size_t{samples}), middles(samples); // two mesh vertices per sample, and their middle
    std::vector<f64> endElevations(ends.size()), truth(samples);
    for (u32 level = 0; level <= maxLevel; ++level) {
        Random random(Seed{level}.child("terrain level errors"));
        for (size_t k = 0; k < samples; ++k) {
            const u32 patches = 1u << level;
            const PatchId id{static_cast<u8>(random.below(6)), static_cast<u8>(level), random.below(patches),
                             random.below(patches)};
            // Middle of a cell's side or diagonal, where the flat mesh strays furthest from a curved surface.
            const u32 middle = random.below(3);
            const ParentEnds e = parentEnds(2 * random.below(n) + (middle != 1), 2 * random.below(n) + (middle != 0));
            ends[2 * k] = patchDirection(id, e.i0, e.j0, 2 * n);
            ends[2 * k + 1] = patchDirection(id, e.i1, e.j1, 2 * n);
        }
        surface.elevations(ends, levelWavelength(planet, n, level), endElevations);
        for (size_t k = 0; k < samples; ++k) {
            const dvec3 mesh = 0.5 * (ends[2 * k] * (planet.radius + endElevations[2 * k]) +
                                      ends[2 * k + 1] * (planet.radius + endElevations[2 * k + 1]));
            const f64 length = glm::length(mesh);
            middles[k] = mesh / length;
            distances[k] = length - planet.radius;
        }
        surface.elevations(middles, 0.0, truth);
        for (size_t k = 0; k < samples; ++k) distances[k] = std::abs(distances[k] - truth[k]);
        const auto rank = static_cast<size_t>(std::ceil(quantile * samples)) - 1;
        std::nth_element(distances.begin(), distances.begin() + static_cast<std::ptrdiff_t>(rank), distances.end());
        errors[level] = distances[rank];
    }
    for (u32 level = maxLevel; level-- > 0;) errors[level] = std::max(errors[level], errors[level + 1]);
    return errors;
}

f64 meshElevation(const PlanetSurface& surface, u32 cells, const PatchId& id, const dvec3& direction) {
    const PlanetDesc& planet = surface.desc();
    const FacePoint at = directionToFace(direction);
    const f64 patches = static_cast<f64>(u64{1} << id.level);
    const f64 u = std::clamp(at.s * patches - id.x, 0.0, 1.0) * cells;
    const f64 v = std::clamp(at.t * patches - id.y, 0.0, 1.0) * cells;
    const u32 i = std::min(static_cast<u32>(u), cells - 1), j = std::min(static_cast<u32>(v), cells - 1);
    // The cell's two triangles share the diagonal from (0, 0) to (1, 1).
    const bool below = u - i >= v - j;
    const dvec3 directions[3] = {patchDirection(id, i, j, cells), patchDirection(id, i + 1, j + 1, cells),
                                 patchDirection(id, i + (below ? 1 : 0), j + (below ? 0 : 1), cells)};
    f64 elevations[3];
    surface.elevations(directions, levelWavelength(planet, cells, id.level), elevations);
    dvec3 corner[3];
    for (int k = 0; k < 3; ++k) corner[k] = directions[k] * (planet.radius + elevations[k]);
    // Where the ray from the planet centre meets the triangle's plane.
    const dvec3 normal = glm::cross(corner[1] - corner[0], corner[2] - corner[0]);
    return glm::dot(normal, corner[0]) / glm::dot(normal, direction) - planet.radius;
}

PatchMesher::PatchMesher(const PlanetSurface& surface, const MeshSettings& settings, std::vector<f64> levelErrors)
    : m_surface(surface), m_settings(settings), m_errors(std::move(levelErrors)) {
    EXO_ASSERT(settings.cells >= 4 && settings.cells % 2 == 0);
}

std::shared_ptr<const std::vector<PatchMesher::Height>> PatchMesher::takeParent(const PatchId& id) const {
    const std::lock_guard lock(m_mutex);
    const auto found = m_cache.find(id.parent().key());
    if (found == m_cache.end()) return nullptr;
    Cached& entry = found->second;
    auto grid = entry.grid;
    entry.childrenServed = static_cast<u8>(entry.childrenServed | 1u << ((id.x & 1) + 2 * (id.y & 1)));
    if (entry.childrenServed == 0xF) {
        m_ages.erase(entry.age);
        m_cache.erase(found);
    } else {
        m_ages.splice(m_ages.begin(), m_ages, entry.age);
    }
    return grid;
}

void PatchMesher::keep(const PatchId& id, std::vector<Height> grid) const {
    auto shared = std::make_shared<const std::vector<Height>>(std::move(grid));
    const std::lock_guard lock(m_mutex);
    const auto [entry, isNew] = m_cache.try_emplace(id.key());
    if (isNew) entry->second.age = m_ages.insert(m_ages.begin(), id.key());
    entry->second.grid = std::move(shared);
    entry->second.childrenServed = 0;
    if (m_cache.size() > m_settings.cachedParents) {
        m_cache.erase(m_ages.back());
        m_ages.pop_back();
    }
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
    std::vector<dvec3> directions(side);
    std::vector<SurfaceSample> samples(side);
    const bool keeping = m_settings.cachedParents > 0;
    std::vector<Height> heights(keeping ? gridVertexCount(n) : 0);
    const auto cached = keeping && id.level > 0 ? takeParent(id) : nullptr;
    for (u32 j = 0; j < side; ++j) { // a row at a time: neighbours are cheaper together, and cancelling stays quick
        if (cancel.cancelled()) return nullptr;
        for (u32 i = 0; i < side; ++i) directions[i] = patchDirection(id, i, j, n);
        m_surface.sampleBatch(directions, wavelength, samples);
        for (u32 i = 0; i < side; ++i) {
            const u32 at = j * side + i;
            own[at] = surfacePoint(planet, directions[i], samples[i]);
            TerrainVertex& v = patch->vertices[at];
            v.elevation = static_cast<f32>(samples[i].elevation);
            packBiomes(samples[i], v);
            if (keeping) heights[at] = {samples[i].elevation, own[at].normal};
        }
        if (id.level == 0 || j % 2 != 0) continue;
        // Every second vertex of every second row is a parent vertex: take exactly what the parent has there.
        const u32 count = n / 2 + 1;
        if (cached) {
            // This patch covers one quarter of its parent's grid.
            const u32 row = (id.y & 1) * (n / 2) + j / 2, column = (id.x & 1) * (n / 2);
            for (u32 k = 0; k < count; ++k) {
                const Height& h = (*cached)[row * side + column + k];
                parent[j * side + 2 * k] = {directions[2 * k] * (planet.radius + h.elevation), h.normal};
            }
            continue;
        }
        for (u32 k = 0; k < count; ++k) directions[k] = directions[2 * k];
        m_surface.sampleBatch(std::span(directions).first(count), 2.0 * wavelength, std::span(samples).first(count));
        for (u32 k = 0; k < count; ++k) parent[j * side + 2 * k] = surfacePoint(planet, directions[k], samples[k]);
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
                const ParentEnds e = parentEnds(i, j);
                const Point &a = parent[e.j0 * side + e.i0], &b = parent[e.j1 * side + e.i1];
                v.morphOffset = vec3(0.5 * (a.position + b.position) - own[at].position);
                v.morphNormal = vec3(glm::normalize(a.normal + b.normal));
            }
            patch->minElevation = std::min(patch->minElevation, v.elevation);
            patch->maxElevation = std::max(patch->maxElevation, v.elevation);
        }

    const f64 skirt = kSkirtSize * vertexSpacing(planet, n, id.level);
    for (u32 k = gridVertexCount(n); k < patchVertexCount(n); ++k) {
        const uvec2 p = gridPoint(k, n);
        TerrainVertex& v = patch->vertices[k];
        v = patch->vertices[p.y * side + p.x];
        // Outward as well as down, so that it also covers a gap seen from straight above, under the neighbour.
        const u32 inward = std::clamp(p.y, 1u, n - 1) * side + std::clamp(p.x, 1u, n - 1);
        const dvec3 top = own[p.y * side + p.x].position, up = glm::normalize(top);
        dvec3 out = top - own[inward].position;
        if (p.x > 0 && p.x < n) out = top - own[(p.y == 0 ? 1 : n - 1) * side + p.x].position;
        if (p.y > 0 && p.y < n) out = top - own[p.y * side + (p.x == 0 ? 1 : n - 1)].position;
        out = glm::normalize(out - up * glm::dot(out, up));
        v.position += vec3((out - up) * skirt);
    }
    for (const TerrainVertex& v : patch->vertices)
        patch->boundingRadius = std::max(
            {patch->boundingRadius, f64{glm::length(v.position)}, f64{glm::length(v.position + v.morphOffset)}});
    if (keeping) keep(id, std::move(heights));
    return patch;
}

} // namespace exo::terrain
