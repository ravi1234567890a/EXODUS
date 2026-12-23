#include "terrain/patch_mesher.h"

#include "terrain/topology.h"
#include "terrain_test_surface.h"

#include <doctest.h>

#include <cstring>
#include <map>

using namespace exo;
using namespace exo::terrain;
using exo::test::WavePlanet;

namespace {
constexpr u32 kCells = 16;

std::unique_ptr<TerrainPatch> buildPatch(const PlanetSurface& surface, const PatchId& id) {
    return PatchMesher(surface, {kCells}, std::vector<f64>(25, 1.0)).build(id, 7, {});
}
const TerrainVertex& vertexAt(const TerrainPatch& p, u32 i, u32 j) { return p.vertices[j * (kCells + 1) + i]; }
dvec3 worldAt(const TerrainPatch& p, u32 i, u32 j) { return p.origin + dvec3(vertexAt(p, i, j).position); }
} // namespace

TEST_CASE("mesher: shared edges agree in position and normal, across every cube edge") {
    const WavePlanet planet;
    for (const u8 level : {u8{0}, u8{3}, u8{11}, u8{17}}) {
        const u32 last = (1u << level) - 1;
        const f64 size = planet.desc().radius * maxPatchDiameter(level);
        for (u8 face = 0; face < 6; ++face)
            for (int e = 0; e < 4; ++e) {
                PatchId id{face, level, last / 3, last / 3};
                if (e < 2)
                    id.x = e == 0 ? 0 : last; // against the cube edge
                else
                    id.y = e == 2 ? 0 : last;
                const PatchId other = neighbour(id, static_cast<Edge>(e));
                REQUIRE(other.face != face);
                const auto a = buildPatch(planet, id), b = buildPatch(planet, other);
                int matched = 0;
                for (u32 k = 0; k < gridVertexCount(kCells); ++k) {
                    const uvec2 p = gridPoint(k, kCells);
                    if (!(e == 0 ? p.x == 0 : e == 1 ? p.x == kCells : e == 2 ? p.y == 0 : p.y == kCells)) continue;
                    const dvec3 d = patchDirection(id, p.x, p.y, kCells);
                    for (u32 m = 0; m < gridVertexCount(kCells); ++m) {
                        const uvec2 q = gridPoint(m, kCells);
                        if (patchDirection(other, q.x, q.y, kCells) != d) continue;
                        ++matched;
                        REQUIRE(glm::distance(worldAt(*a, p.x, p.y), worldAt(*b, q.x, q.y)) < 1e-6 * size + 1e-8);
                        REQUIRE(a->vertices[k].normal == b->vertices[m].normal);
                        REQUIRE(a->vertices[k].elevation == b->vertices[m].elevation);
                    }
                }
                REQUIRE(matched == kCells + 1);
            }
    }
}

TEST_CASE("mesher: a fully blended patch lies on its parent's triangles") {
    const WavePlanet planet;
    for (const PatchId& parentId : {PatchId{2, 0, 0, 0}, PatchId{1, 6, 0, 63}, PatchId{5, 15, 1234, 30000}}) {
        const auto parent = buildPatch(planet, parentId);
        const f64 tolerance = 1e-6 * planet.desc().radius * maxPatchDiameter(parentId.level) + 1e-8;
        for (u32 q = 0; q < 4; ++q) {
            const auto child = buildPatch(planet, parentId.child(q));
            for (u32 j = 0; j <= kCells; ++j)
                for (u32 i = 0; i <= kCells; ++i) {
                    const TerrainVertex& v = vertexAt(*child, i, j);
                    const dvec3 blended = child->origin + dvec3(v.position) + dvec3(v.morphOffset);
                    const u32 pi = i + (q & 1) * kCells, pj = j + (q >> 1) * kCells; // in half parent cells
                    const dvec3 on =
                        0.5 * (worldAt(*parent, pi / 2, pj / 2) + worldAt(*parent, (pi + 1) / 2, (pj + 1) / 2));
                    REQUIRE(glm::distance(blended, on) < tolerance);
                    if (pi % 2 == 0 && pj % 2 == 0)
                        REQUIRE(glm::distance(v.morphNormal, vertexAt(*parent, pi / 2, pj / 2).normal) < 1e-6f);
                }
        }
    }
}

TEST_CASE("mesher: normals match the geometry, also at poles and cube corners") {
    const WavePlanet planet(1.5e6, 1.0e6, 2000.0);
    const u8 level = 9; // well below the shortest wave
    const u32 last = (1u << level) - 1, middle = 1u << (level - 1);
    for (const PatchId& id : {PatchId{2, level, middle, middle}, PatchId{3, level, middle - 1, middle},
                              PatchId{0, level, last, last}, PatchId{4, level, 0, 0}, PatchId{5, level, 100, 300}}) {
        const auto p = buildPatch(planet, id);
        for (u32 j = 1; j < kCells; ++j)
            for (u32 i = 1; i < kCells; ++i) {
                const dvec3 ds = worldAt(*p, i + 1, j) - worldAt(*p, i - 1, j);
                const dvec3 dt = worldAt(*p, i, j + 1) - worldAt(*p, i, j - 1);
                const dvec3 geometric = glm::normalize(glm::cross(ds, dt));
                REQUIRE(glm::distance(geometric, dvec3(vertexAt(*p, i, j).normal)) < 0.02);
            }
    }
}

TEST_CASE("mesher: triangles face outwards and the surface is closed at level 0") {
    const WavePlanet planet;
    const std::vector<u32> indices = patchIndices(kCells);
    REQUIRE(indices.size() == 6 * kCells * kCells + 24 * kCells);
    for (u32 v : indices) REQUIRE(v < patchVertexCount(kCells));

    // Count directed edges by position: on a closed, consistently wound surface each appears once each way.
    using Key = std::tuple<f64, f64, f64>;
    std::map<std::pair<Key, Key>, int> directed;
    f64 volume = 0;
    for (u8 face = 0; face < 6; ++face) {
        const PatchId id{face, 0, 0, 0};
        const auto p = buildPatch(planet, id);
        const auto key = [&](u32 v) {
            const uvec2 g = gridPoint(v, kCells);
            const dvec3 d = patchDirection(id, g.x, g.y, kCells);
            return Key{d.x, d.y, d.z};
        };
        for (u32 t = 0; t < 6 * kCells * kCells; t += 3) {
            dvec3 w[3];
            for (u32 c = 0; c < 3; ++c) {
                w[c] = p->origin + dvec3(p->vertices[indices[t + c]].position);
                ++directed[{key(indices[t + c]), key(indices[t + (c + 1) % 3])}];
            }
            const dvec3 normal = glm::cross(w[1] - w[0], w[2] - w[0]);
            REQUIRE(glm::dot(normal, w[0]) > 0);
            volume += glm::dot(w[0], glm::cross(w[1], w[2])) / 6;
        }
    }
    int open = 0;
    for (const auto& [e, count] : directed) open += count != 1 || !directed.contains({e.second, e.first});
    CHECK(open == 0);
    CHECK(volume == doctest::Approx(4.18879 * std::pow(planet.desc().radius, 3)).epsilon(0.01));
}

TEST_CASE("mesher: skirts reach down and out from their edge, and show from above") {
    const WavePlanet planet;
    const auto p = buildPatch(planet, {4, 8, 40, 90});
    const std::vector<u32> indices = patchIndices(kCells);
    const dvec3 up = glm::normalize(p->origin);
    for (u32 k = gridVertexCount(kCells); k < patchVertexCount(kCells); ++k) {
        const uvec2 g = gridPoint(k, kCells);
        REQUIRE((g.x == 0 || g.y == 0 || g.x == kCells || g.y == kCells));
        const dvec3 step(p->vertices[k].position - vertexAt(*p, g.x, g.y).position);
        REQUIRE(glm::dot(step, up) < 0);
        // Outward: further from the patch centre along the ground than the edge it hangs from.
        const dvec3 edge(vertexAt(*p, g.x, g.y).position);
        REQUIRE(glm::dot(step - up * glm::dot(step, up), edge - up * glm::dot(edge, up)) > 0);
    }
    for (size_t t = 6 * kCells * kCells; t < indices.size(); t += 3) {
        const dvec3 a(p->vertices[indices[t]].position), b(p->vertices[indices[t + 1]].position),
            c(p->vertices[indices[t + 2]].position);
        const dvec3 outward = (a + b + c) / 3.0; // the origin is the patch centre
        REQUIRE(glm::dot(glm::cross(b - a, c - a), outward - up * glm::dot(outward, up)) > 0);
        REQUIRE(glm::dot(glm::cross(b - a, c - a), up) > 0);
    }
}

TEST_CASE("mesher: repeatable, bounded and cancellable") {
    const WavePlanet planet;
    const PatchId id{3, 10, 500, 20};
    const auto a = buildPatch(planet, id), b = buildPatch(planet, id);
    REQUIRE(a->version == 7);
    REQUIRE(std::memcmp(a->vertices.data(), b->vertices.data(), a->vertices.size() * sizeof(TerrainVertex)) == 0);
    for (const TerrainVertex& v : a->vertices) {
        REQUIRE(glm::length(v.position) <= a->boundingRadius + 1e-3);
        REQUIRE((v.elevation >= a->minElevation && v.elevation <= a->maxElevation));
        REQUIRE(v.weights[0] + v.weights[1] + v.weights[2] + v.weights[3] == 255);
    }
    const CancelToken cancel;
    cancel.cancel();
    CHECK(PatchMesher(planet, {kCells}, std::vector<f64>(25, 1.0)).build(id, 1, cancel) == nullptr);
}

namespace {
class Counting final : public PlanetSurface {
public:
    const PlanetDesc& desc() const override { return planet.desc(); }
    f64 elevation(const dvec3& d, f64 wavelength) const override { return planet.elevation(d, wavelength); }
    SurfaceSample sample(const dvec3& d, f64 wavelength) const override {
        ++sampled;
        return planet.sample(d, wavelength);
    }
    WavePlanet planet;
    mutable size_t sampled = 0;
};
} // namespace

TEST_CASE("mesher: a child of a patch just built reuses its samples and comes out the same") {
    const Counting surface;
    const PatchMesher mesher(surface, {kCells}, std::vector<f64>(25, 1.0));
    const PatchId parent{2, 9, 100, 57};
    REQUIRE(mesher.build(parent, 7, {}));
    for (u8 child = 0; child < 4; ++child) {
        const PatchId id{2, 10, 200u + (child & 1), 114u + (child >> 1)};
        surface.sampled = 0;
        const auto reused = mesher.build(id, 7, {});
        CHECK(surface.sampled == gridVertexCount(kCells));
        surface.sampled = 0;
        const auto fresh = buildPatch(surface, id);
        CHECK(surface.sampled == gridVertexCount(kCells) + gridVertexCount(kCells / 2));
        REQUIRE(std::memcmp(reused->vertices.data(), fresh->vertices.data(),
                            fresh->vertices.size() * sizeof(TerrainVertex)) == 0);
    }
    // All four children have had the parent's samples, so they were let go.
    surface.sampled = 0;
    REQUIRE(mesher.build({2, 10, 200, 114}, 7, {}));
    CHECK(surface.sampled == gridVertexCount(kCells) + gridVertexCount(kCells / 2));
}

TEST_CASE("level errors hold for the promised share of the surface") {
    const WavePlanet planet;
    const auto errors = estimateLevelErrors(planet, {kCells}, 16, 0.95);
    const auto extremes = estimateLevelErrors(planet, {kCells}, 16, 1.0);
    for (size_t level = 1; level < errors.size(); ++level) {
        CHECK(errors[level] < errors[level - 1]);
        CHECK(errors[level] < extremes[level]);
    }
    Random random(Seed{9}.child("check"));
    for (const u8 level : {u8{3}, u8{8}, u8{14}}) {
        int within = 0, total = 0;
        for (int k = 0; k < 40; ++k) {
            const PatchId id{static_cast<u8>(random.below(6)), level, random.below(1u << level),
                             random.below(1u << level)};
            const auto p = buildPatch(planet, id);
            for (u32 j = 0; j < kCells; ++j)
                for (u32 i = 0; i < kCells; ++i) { // middle of each cell, on the shared diagonal
                    const dvec3 mesh = 0.5 * (worldAt(*p, i, j) + worldAt(*p, i + 1, j + 1));
                    const f64 truth = planet.desc().radius + planet.elevation(glm::normalize(mesh), 0);
                    within += std::abs(glm::length(mesh) - truth) <= errors[level];
                    ++total;
                }
        }
        CHECK(within >= 0.92 * total); // the diagonal's middle is the worst of the sampled places
    }
}

TEST_CASE("mesher: the height of a patch's mesh matches its triangles") {
    const WavePlanet planet;
    const PatchId id{4, 7, 30, 61};
    const auto p = buildPatch(planet, id);
    const std::vector<u32> indices = patchIndices(kCells);
    Random random(Seed{21}.child("mesh height"));
    for (int k = 0; k < 200; ++k) {
        const size_t t = 3 * random.below(2 * kCells * kCells);
        f64 a = random.next01(), b = random.next01();
        if (a + b > 1) a = 1 - a, b = 1 - b;
        const auto corner = [&](size_t i) { return p->origin + dvec3(p->vertices[indices[t + i]].position); };
        const dvec3 point = corner(0) * (1 - a - b) + corner(1) * a + corner(2) * b;
        const f64 height = meshElevation(planet, kCells, id, glm::normalize(point));
        CHECK(std::abs(height - (glm::length(point) - planet.desc().radius)) < 0.01);
    }
}
