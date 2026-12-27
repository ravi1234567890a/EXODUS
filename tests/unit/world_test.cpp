#include "core/random.h"
#include "world/frames.h"
#include "world/patch.h"
#include "world/planet.h"

#include <doctest.h>

#include <bit>
#include <set>

using namespace exo;

namespace {
bool sameBits(const dvec3& a, const dvec3& b) {
    return std::bit_cast<u64>(a.x) == std::bit_cast<u64>(b.x) && std::bit_cast<u64>(a.y) == std::bit_cast<u64>(b.y) &&
           std::bit_cast<u64>(a.z) == std::bit_cast<u64>(b.z);
}
} // namespace

TEST_CASE("seed derivation is fixed forever: saves depend on these values") {
    constexpr Seed universe{42};
    CHECK(mix64(0) == 0xE220A8397B1DCDAFull); // reference SplitMix64 output
    static_assert(universe.child("planet", 1) == universe.child("planet", 1));
    CHECK(universe.child("planet", 0).value == 16136172864318494126ull);
}

TEST_CASE("seeds: names, indices and neighbouring parents give unrelated children") {
    std::set<u64> seen;
    for (u64 parent = 0; parent < 50; ++parent)
        for (const char* domain : {"planet", "moon", "craters", "biome"})
            for (u64 i = 0; i < 50; ++i) seen.insert(Seed{parent}.child(domain, i).value);
    CHECK(seen.size() == 50 * 4 * 50);

    // Flipping one bit of the parent flips about half the bits of the child.
    f64 flipped = 0;
    for (int bit = 0; bit < 64; ++bit)
        flipped += std::popcount(Seed{7}.child("x").value ^ Seed{7ull ^ (1ull << bit)}.child("x").value);
    CHECK(flipped / 64 == doctest::Approx(32).epsilon(0.1));
}

TEST_CASE("random streams stay in range and are uniform") {
    Random r(Seed{1}.child("test"));
    f64 sum = 0;
    int buckets[10] = {};
    for (int i = 0; i < 100000; ++i) {
        const f64 v = r.next01();
        REQUIRE((v >= 0.0 && v < 1.0));
        sum += v;
        ++buckets[r.below(10)];
    }
    CHECK(sum / 100000 == doctest::Approx(0.5).epsilon(0.01));
    for (int b : buckets) CHECK(b == doctest::Approx(10000).epsilon(0.05));
}

TEST_CASE("frames: a point standing on a rotating planet moves with it") {
    FrameTree t;
    const FrameId sun = t.create({});
    const dvec3 orbit(1.5e11, 0, 0), orbitVelocity(0, 0, -29780);
    const FrameId planet = t.create(sun, {orbit, orbitVelocity, {1, 0, 0, 0}, dvec3(0)});
    const f64 omega = 7.292e-5;
    const FrameId surface = t.create(planet, {dvec3(0), dvec3(0), {1, 0, 0, 0}, dvec3(0, omega, 0)});

    KinematicState standing;
    standing.frame = surface;
    standing.position = dvec3(6.371e6, 0, 0);
    const KinematicState inertial = t.convert(standing, sun);
    CHECK(glm::length(inertial.velocity - orbitVelocity) == doctest::Approx(omega * 6.371e6)); // about 465 m/s
    CHECK(inertial.velocity.z < orbitVelocity.z); // +Y rotation carries +X towards -Z

    const KinematicState back = t.convert(inertial, surface);
    CHECK(glm::length(back.position - standing.position) < 1e-4); // rounding at 1 AU
    CHECK(glm::length(back.velocity) < 1e-9);
}

TEST_CASE("frames: sibling conversion, rotation and direction") {
    FrameTree t;
    const FrameId root = t.create({});
    const dquat quarter = glm::angleAxis(1.5707963267948966, dvec3(0, 1, 0));
    const FrameId a = t.create(root, {dvec3(10, 0, 0), dvec3(0), quarter, dvec3(0)});
    const FrameId b = t.create(root, {dvec3(0, 5, 0), dvec3(0), {1, 0, 0, 0}, dvec3(0)});
    CHECK(glm::length(t.convertPosition({a, dvec3(1, 0, 0)}, b) - dvec3(10, -5, -1)) < 1e-12);
    CHECK(glm::length(t.convertDirection(a, dvec3(1, 0, 0), b) - dvec3(0, 0, -1)) < 1e-12);
    CHECK(glm::length(t.convertDirection(b, dvec3(0, 0, -1), a) - dvec3(1, 0, 0)) < 1e-12);
}

TEST_CASE("cube sphere: directions are unit length and invert") {
    for (u8 face = 0; face < 6; ++face)
        for (int i = 1; i < 20; ++i)
            for (int j = 1; j < 20; ++j) {
                const FacePoint p{face, i / 20.0, j / 20.0};
                const dvec3 d = faceToDirection(p);
                REQUIRE(glm::length(d) == doctest::Approx(1.0).epsilon(1e-15));
                const FacePoint q = directionToFace(d);
                REQUIRE(q.face == face);
                REQUIRE(std::abs(q.s - p.s) < 1e-14);
                REQUIRE(std::abs(q.t - p.t) < 1e-14);
            }
}

TEST_CASE("cube sphere: every face has outward counter-clockwise winding") {
    for (u8 face = 0; face < 6; ++face) {
        const dvec3 o = faceToDirection({face, 0.5, 0.5});
        const dvec3 s = faceToDirection({face, 0.6, 0.5}) - o, t = faceToDirection({face, 0.5, 0.6}) - o;
        CHECK(glm::dot(glm::cross(s, t), o) > 0.0);
    }
}

TEST_CASE("cube sphere: the twelve shared edges are bit-identical from both faces") {
    // Every boundary point of every face must be found, bit for bit, on another face's boundary.
    constexpr int n = 64;
    std::vector<dvec3> boundary[6];
    for (u8 f = 0; f < 6; ++f)
        for (int i = 0; i <= n; ++i)
            for (const auto& [s, t] : {std::pair{i, 0}, {i, n}, {0, i}, {n, i}})
                boundary[f].push_back(faceToDirection({f, s / f64(n), t / f64(n)}));
    int unmatched = 0;
    for (int f = 0; f < 6; ++f)
        for (const dvec3& d : boundary[f]) {
            bool found = false;
            for (int g = 0; g < 6 && !found; ++g)
                if (g != f)
                    for (const dvec3& e : boundary[g]) found = found || sameBits(d, e);
            unmatched += !found;
        }
    CHECK(unmatched == 0);
}

TEST_CASE("patches: children share the parent's points exactly") {
    const PatchId parent{3, 9, 211, 87};
    for (u32 q = 0; q < 4; ++q) {
        const PatchId c = parent.child(q);
        CHECK(c.parent() == parent);
        for (u32 i = 0; i <= 32; i += 2)
            for (u32 j = 0; j <= 32; j += 2)
                REQUIRE(sameBits(patchDirection(c, i, j, 32),
                                 patchDirection(parent, i / 2 + (q & 1) * 16, j / 2 + (q >> 1) * 16, 32)));
    }
    CHECK(parent.key() != parent.child(0).key());
    const PatchId deepest{5, PatchId::kMaxLevel, (1u << 24) - 1, 12345};
    CHECK(PatchId::fromKey(deepest.key()) == deepest);
}

TEST_CASE("surface normal of a slope") {
    PlanetDesc p;
    p.radius = 1000;
    SurfaceSample s;
    s.slope = dvec3(0, 0, 1); // rises 1 m per metre towards +Z
    const dvec3 n = surfaceNormal(p, dvec3(0, 1, 0), s);
    CHECK(n.y == doctest::Approx(std::sqrt(0.5)));
    CHECK(n.z == doctest::Approx(-std::sqrt(0.5)));
}
