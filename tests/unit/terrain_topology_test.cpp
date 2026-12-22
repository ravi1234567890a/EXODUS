#include "terrain/topology.h"

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <set>

using namespace exo;
using namespace exo::terrain;

namespace {

std::vector<PatchId> allPatches(u8 level) {
    std::vector<PatchId> out;
    for (u8 face = 0; face < 6; ++face)
        for (u32 y = 0; y < (1u << level); ++y)
            for (u32 x = 0; x < (1u << level); ++x) out.push_back({face, level, x, y});
    return out;
}

std::array<dvec3, 4> cornersOf(const PatchId& id) { // by Corner
    return {patchDirection(id, 0, 0, 1), patchDirection(id, 1, 0, 1), patchDirection(id, 0, 1, 1),
            patchDirection(id, 1, 1, 1)};
}

int sharedCorners(const PatchId& a, const PatchId& b) {
    int shared = 0;
    for (const dvec3& p : cornersOf(a))
        for (const dvec3& q : cornersOf(b)) shared += p == q; // exact on purpose
    return shared;
}

bool hasCorner(const PatchId& id, const dvec3& p) {
    const auto c = cornersOf(id);
    return std::find(c.begin(), c.end(), p) != c.end();
}

} // namespace

TEST_CASE("neighbours: every edge step shares exactly that edge, on all faces") {
    constexpr int edgeCorners[4][2] = {{0, 2}, {1, 3}, {0, 1}, {2, 3}};
    for (u8 level = 0; level <= 4; ++level)
        for (const PatchId& id : allPatches(level))
            for (int e = 0; e < 4; ++e) {
                const PatchId other = neighbour(id, static_cast<Edge>(e));
                REQUIRE(other.level == level);
                REQUIRE(!(other == id));
                REQUIRE(sharedCorners(id, other) == 2);
                for (int c : edgeCorners[e]) REQUIRE(hasCorner(other, cornersOf(id)[static_cast<size_t>(c)]));
                bool mutual = false;
                for (int back = 0; back < 4; ++back) mutual |= neighbour(other, static_cast<Edge>(back)) == id;
                REQUIRE(mutual);
            }
}

TEST_CASE("neighbours: corner steps share that corner; only the 8 cube corners have none") {
    for (u8 level = 1; level <= 4; ++level) {
        int missing = 0;
        for (const PatchId& id : allPatches(level))
            for (size_t c = 0; c < 4; ++c) {
                const auto other = neighbour(id, kCornerSteps[c]);
                if (!other) {
                    ++missing;
                    const dvec3 d = cornersOf(id)[c];
                    REQUIRE(std::abs(d.x) == doctest::Approx(std::sqrt(1.0 / 3.0)));
                    REQUIRE(std::abs(d.y) == doctest::Approx(std::sqrt(1.0 / 3.0)));
                    continue;
                }
                REQUIRE(hasCorner(*other, cornersOf(id)[c]));
                REQUIRE(sharedCorners(id, *other) == 1);
            }
        CHECK(missing == 24); // three patches at each cube corner
    }
}

TEST_CASE("neighbours: the finest level works") {
    const u32 last = (1u << PatchId::kMaxLevel) - 1;
    for (u8 face = 0; face < 6; ++face) {
        const PatchId id{face, PatchId::kMaxLevel, last, last / 2};
        const PatchId other = neighbour(id, Edge::MaxS);
        CHECK(other.face != face);
        CHECK(sharedCorners(id, other) == 2);
    }
}

TEST_CASE("patches at the poles surround them") {
    for (const u8 face : {u8{2}, u8{3}}) {
        const dvec3 pole(0, face == 2 ? 1 : -1, 0);
        std::set<u64> ring;
        PatchId id{face, 6, 32, 32};
        for (const Edge step : {Edge::MinS, Edge::MinT, Edge::MaxS, Edge::MaxT}) {
            REQUIRE(hasCorner(id, pole));
            REQUIRE(PatchOutline(id).distance(pole) < 1e-15);
            ring.insert(id.key());
            id = neighbour(id, step);
        }
        CHECK(ring.size() == 4);
    }
}

TEST_CASE("patch diameter bound holds and is not wasteful") {
    for (u8 level = 0; level <= 6; ++level) {
        f64 largest = 0;
        for (const PatchId& id : allPatches(level)) {
            const auto c = cornersOf(id);
            for (const dvec3& p : c)
                for (const dvec3& q : c) largest = std::max(largest, glm::distance(p, q));
        }
        CHECK(largest <= maxPatchDiameter(level));
        if (level >= 4) CHECK(largest > 0.75 * maxPatchDiameter(level));
    }
    // The bound's constant: the steepest stretch of the mapping, by fine sampling.
    f64 stretch = 0;
    for (int i = 0; i < 4000; ++i)
        for (const f64 t : {0.5, 0.6, 0.75, 1.0}) {
            const f64 s = i / 4000.0;
            stretch = std::max(
                stretch, glm::distance(faceToDirection({0, s, t}), faceToDirection({0, s + 1 / 4000.0, t})) * 4000);
        }
    CHECK(stretch <= 1.7321);
    CHECK(stretch > 1.70);
}

TEST_CASE("distance to a patch matches a brute-force search") {
    Random random(Seed{5}.child("distance"));
    for (int k = 0; k < 300; ++k) {
        const u8 level = static_cast<u8>(random.below(5));
        const PatchId id{static_cast<u8>(random.below(6)), level, random.below(1u << level), random.below(1u << level)};
        const dvec3 d = glm::normalize(dvec3(random.range(-1, 1), random.range(-1, 1), random.range(-1, 1)));
        f64 brute = 2;
        constexpr u32 n = 48;
        for (u32 j = 0; j <= n; ++j)
            for (u32 i = 0; i <= n; ++i) brute = std::min(brute, glm::distance(d, patchDirection(id, i, j, n)));
        const f64 exact = PatchOutline(id).distance(d);
        REQUIRE(exact <= brute + 1e-12);
        REQUIRE(exact >= brute - maxPatchDiameter(level) / n);
    }
    CHECK(PatchOutline({4, 20, 77, 99}).distance(patchDirection({4, 20, 77, 99}, 1, 1, 2)) == 0.0);
}
