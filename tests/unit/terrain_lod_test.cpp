#include "terrain/lod.h"
#include "terrain/patch_mesher.h"
#include "terrain_test_surface.h"

#include <doctest.h>

#include <bit>
#include <chrono>
#include <map>
#include <set>
#include <unordered_map>

using namespace exo;
using namespace exo::terrain;
using exo::test::WavePlanet;

namespace {

constexpr u32 kCells = 8;
constexpr f64 kPixels = 1385.0; // 1600 pixels high, 60 degree field of view
constexpr u32 kMaxLevel = 14;

struct World {
    WavePlanet planet{1.5e6, 1.0e6, 50.0};
    std::vector<f64> errors = estimateLevelErrors(planet, {kCells}, kMaxLevel);
    PatchMesher mesher{planet, {kCells}, errors};
    f64 pixelError = 8; // the test grid is coarse
    LodSettings settings{.pixelError = pixelError, .maxLevel = kMaxLevel};

    dvec3 above(const dvec3& direction, f64 height) const {
        const dvec3 d = glm::normalize(direction);
        return d * (planet.desc().radius + planet.elevation(d, 0) + height);
    }
};
const World& world() {
    static const World w;
    return w;
}

// Builds what is asked for, at once or after a delay that differs per patch.
class Store final : public ResidentPatches {
public:
    explicit Store(u32 maxDelay = 0) : m_maxDelay(maxDelay) {}
    std::optional<Elevations> find(const PatchId& id) const override {
        const auto it = m_patches.find(id.key());
        if (it == m_patches.end()) return {};
        return Elevations{it->second->minElevation, it->second->maxElevation};
    }
    const TerrainPatch& get(const PatchId& id) const { return *m_patches.at(id.key()); }
    void serve(const LodFrame& f) {
        std::set<u64> wanted;
        for (const PatchRequest& r : f.requests) {
            wanted.insert(r.id.key());
            if (m_patches.contains(r.id.key())) continue;
            const u32 delay = m_maxDelay ? static_cast<u32>(mix64(r.id.key()) % m_maxDelay) : 0;
            const u32 due = m_due.try_emplace(r.id.key(), m_frame + delay).first->second;
            if (due <= m_frame) m_patches[r.id.key()] = world().mesher.build(r.id, 0, {});
        }
        // Hostile on purpose: whatever is not wanted goes at once.
        std::erase_if(m_patches, [&](const auto& p) { return !wanted.contains(p.first); });
        std::erase_if(m_due, [&](const auto& p) { return !wanted.contains(p.first); });
        ++m_frame;
    }

private:
    std::map<u64, std::unique_ptr<TerrainPatch>> m_patches;
    std::map<u64, u32> m_due;
    u32 m_maxDelay, m_frame = 0;
};

const LodFrame& settle(LodSelector& lod, Store& store, const LodView& view, int updates = 60) {
    for (int i = 0; i < updates; ++i) store.serve(lod.update(view, store, 1.0));
    return lod.update(view, store, 1.0);
}

// Directions are bit-identical wherever patches meet, so they can serve as keys.
struct DirectionHash {
    size_t operator()(const dvec3& d) const {
        return mix64(std::bit_cast<u64>(d.x) ^ mix64(std::bit_cast<u64>(d.y) ^ mix64(std::bit_cast<u64>(d.z))));
    }
};
template <class T> using DirectionMap = std::unordered_map<dvec3, T, DirectionHash>;

struct Blended {
    dvec3 position;
    f64 size; // of the patch, for the rounding allowance
};

Blended blend(const LodFrame& f, const DrawnPatch& d, const TerrainPatch& p, const dvec3& camera, u32 i, u32 j) {
    const TerrainVertex& v = p.vertices[j * (kCells + 1) + i];
    const dvec3 at = p.origin + dvec3(v.position);
    const f32 m = morphFactor(f.morph, d, i, j, kCells, static_cast<f32>(glm::distance(at, camera)), v.elevation);
    if (!(m >= 0 && m <= 1)) FAIL("blend out of range: ", m);
    return {at + dvec3(v.morphOffset) * f64{m}, 1.5e6 * maxPatchDiameter(d.id.level)};
}

// Every point that several patches share must coincide after blending, and an edge against a coarser patch must be
// straight between the coarser patch's vertices. Together: no cracks. Returns the worst gap, over patch size.
f64 worstGap(const LodFrame& f, const Store& store, const dvec3& camera) {
    DirectionMap<Blended> seen;
    f64 worst = 0;
    for (const DrawnPatch& d : f.drawn) {
        const TerrainPatch& p = store.get(d.id);
        for (u32 k = 0; k < gridVertexCount(kCells); ++k) {
            const uvec2 g = gridPoint(k, kCells);
            const bool sSide = g.x == 0 || g.x == kCells, tSide = g.y == 0 || g.y == kCells;
            if (!sSide && !tSide) continue;
            const Blended b = blend(f, d, p, camera, g.x, g.y);
            const u32 along = sSide ? g.y : g.x;
            const size_t edge = sSide ? (g.x ? 1 : 0) : (g.y ? 3 : 2);
            if (along % 2 == 1 && d.edges[edge].lo == 1 && d.edges[edge].hi == 1) {
                const u32 ds = sSide ? 0 : 1, dt = sSide ? 1 : 0;
                const dvec3 middle = 0.5 * (blend(f, d, p, camera, g.x - ds, g.y - dt).position +
                                            blend(f, d, p, camera, g.x + ds, g.y + dt).position);
                worst = std::max(worst, glm::distance(middle, b.position) / b.size);
            }
            const auto [it, isNew] = seen.try_emplace(patchDirection(d.id, g.x, g.y, kCells), b);
            if (!isNew)
                worst =
                    std::max(worst, glm::distance(it->second.position, b.position) / std::max(b.size, it->second.size));
        }
    }
    return worst;
}

void checkCover(const LodFrame& f) {
    f64 area = 0; // of the six unit faces
    std::set<u64> drawn;
    for (const DrawnPatch& d : f.drawn) {
        area += std::ldexp(1.0, -2 * d.id.level);
        drawn.insert(d.id.key());
    }
    REQUIRE(area == 6.0);
    int overlaps = 0, steep = 0;
    for (const DrawnPatch& d : f.drawn) {
        for (PatchId a = d.id; a.level > 0;) overlaps += drawn.contains((a = a.parent()).key());
        // Touching patches differ by one level at most: no neighbour's grandparent or further ancestor is drawn.
        for (const auto& steps : {kEdgeSteps, kCornerSteps})
            for (const Step s : steps)
                if (auto n = neighbour(d.id, s); n && n->level >= 2)
                    for (PatchId a = n->parent(); a.level > 0;) steep += drawn.contains((a = a.parent()).key());
    }
    REQUIRE(overlaps == 0);
    REQUIRE(steep == 0);
}

} // namespace

TEST_CASE("lod: settled views meet the pixel error, cover the planet once and have no cracks") {
    const World& w = world();
    const f64 corner = 1.0;
    // Mid-face, cube edge, cube corner and both poles, from orbit down to eye height.
    for (const dvec3& direction :
         {dvec3(1, 0.2, -0.3), dvec3(1, 1e-4, 1), dvec3(corner, corner, corner), dvec3(0, 1, 0), dvec3(0, -1, 0)})
        for (const f64 height : {3.0e6, 1.0e5, 2.0e3, 2.0}) {
            CAPTURE(height);
            LodSelector lod(w.planet.desc(), w.errors, w.settings);
            Store store;
            const LodView view{w.above(direction, height), kPixels};
            const LodFrame& f = settle(lod, store, view);
            checkCover(f);
            CHECK(worstGap(f, store, view.position) < 1e-6);

            f64 worstPixels = 0;
            u32 finest = 0, limitsMatter = 0;
            for (const DrawnPatch& d : f.drawn) {
                finest = std::max<u32>(finest, d.id.level);
                const TerrainPatch& p = store.get(d.id);
                f64 nearest = 1e30;
                for (const TerrainVertex& v : p.vertices)
                    nearest = std::min(nearest, glm::distance(p.origin + dvec3(v.position), view.position));
                if (d.id.level < kMaxLevel)
                    worstPixels = std::max(worstPixels, w.errors[d.id.level] * kPixels / nearest);
                // The per-vertex distances alone must already close every edge: limits change nothing once settled.
                DrawnPatch free = d;
                free.edges.fill({}), free.corners.fill({});
                for (u32 k = 0; k < gridVertexCount(kCells); ++k) {
                    const uvec2 g = gridPoint(k, kCells);
                    limitsMatter += glm::distance(blend(f, d, p, view.position, g.x, g.y).position,
                                                  blend(f, free, p, view.position, g.x, g.y).position) >
                                    1e-3 * (glm::length(p.vertices[k].morphOffset) + 1e-3);
                }
            }
            CHECK(limitsMatter == 0);
            CHECK(worstPixels <= w.pixelError * 1.0001);
            CHECK(f.drawn.size() < 6000);
            if (height <= 2.0) CHECK(finest == kMaxLevel);
            if (height >= 3.0e6) CHECK(finest < 6);
        }
}

TEST_CASE("lod: no cracks or holes while patches arrive late and at random, then full detail") {
    const World& w = world();
    LodSelector lod(w.planet.desc(), w.errors, w.settings);
    Store store(12);
    // Fall from orbit onto a cube corner region, skim across the corner, then climb away again.
    LodView view{w.above(dvec3(1, 1, 1.05), 2e6), kPixels};
    int drawnFrames = 0;
    for (int i = 0; i < 260; ++i) {
        const f64 t = i / 260.0;
        const f64 height = t < 0.5 ? 2e6 * std::pow(1e-5, t * 2) : 20 * std::pow(1e5, t * 2 - 1);
        view.position = w.above(dvec3(1, 1, 1.05 - 0.1 * t), height);
        const LodFrame& f = lod.update(view, store, 1.0 / 60);
        if (!f.drawn.empty()) {
            ++drawnFrames;
            checkCover(f);
            for (const DrawnPatch& d : f.drawn) REQUIRE(store.find(d.id).has_value());
            if (i % 4 == 0) REQUIRE(worstGap(f, store, view.position) < 1e-6);
        }
        store.serve(f);
    }
    CHECK(drawnFrames > 240);

    // Whatever the history, a settled view is the same as from a fresh start.
    const LodFrame& after = settle(lod, store, view);
    LodSelector fresh(w.planet.desc(), w.errors, w.settings);
    Store freshStore;
    const LodFrame& expected = settle(fresh, freshStore, view);
    REQUIRE(after.drawn.size() == expected.drawn.size());
    for (size_t i = 0; i < after.drawn.size(); ++i) REQUIRE(after.drawn[i].id == expected.drawn[i].id);
}

TEST_CASE("lod: level changes do not pop during a steady flight") {
    const World& w = world();
    LodSelector lod(w.planet.desc(), w.errors, w.settings);
    Store store;
    const dvec3 start(1, 0.3, 0.2);
    LodView view{w.above(start, 5000), kPixels};
    settle(lod, store, view);
    DirectionMap<dvec3> before;
    f64 worst = 0;
    int changes = 0;
    std::set<u64> previous;
    for (int i = 0; i < 200; ++i) {
        view.position = w.above(start + dvec3(0, 0, 1) * (i * 1.5e-5), 5000 - i * 10); // about 25 m a frame
        const LodFrame& f = lod.update(view, store, 1.0 / 60);
        DirectionMap<dvec3> now;
        std::set<u64> drawn;
        for (const DrawnPatch& d : f.drawn) {
            drawn.insert(d.id.key());
            changes += !previous.contains(d.id.key()) && i > 0;
            if (!d.aboveHorizon) continue; // nobody can see it
            for (u32 k = 0; k < gridVertexCount(kCells); ++k) {
                const uvec2 g = gridPoint(k, kCells);
                const dvec3 at = blend(f, d, store.get(d.id), view.position, g.x, g.y).position;
                const dvec3 key = patchDirection(d.id, g.x, g.y, kCells);
                now.emplace(key, at);
                if (const auto it = before.find(key); it != before.end())
                    worst = std::max(worst, glm::distance(at, it->second) * kPixels / glm::distance(at, view.position));
            }
        }
        before = std::move(now);
        previous = std::move(drawn);
        store.serve(f);
    }
    MESSAGE("patches replaced: ", changes, ", largest move of a vertex in one frame: ", worst, " pixels");
    CHECK(changes > 100);
    CHECK(worst < 0.1 * w.pixelError);
}

TEST_CASE("lod: requests are complete, grouped and ordered") {
    const World& w = world();
    LodSelector lod(w.planet.desc(), w.errors, w.settings);
    Store store;
    const LodView view{w.above(dvec3(0.1, 1, 0.1), 100), kPixels};
    CHECK(lod.update(view, store, 0.1).drawn.empty());
    CHECK(lod.update(view, store, 0.1).requests.size() == 6);
    for (int i = 0; i < 12; ++i) store.serve(lod.update(view, store, 1.0));

    const LodFrame& f = lod.update(view, store, 1.0);
    std::map<u64, PatchRequest> byKey;
    std::map<u64, int> groups;
    for (size_t i = 0; i < f.requests.size(); ++i) {
        const PatchRequest& r = f.requests[i];
        REQUIRE(byKey.emplace(r.id.key(), r).second);
        ++groups[r.group];
        if (i) REQUIRE(f.requests[i - 1].priority >= r.priority);
        if (r.id.level > 0) REQUIRE(r.group == r.id.parent().key());
    }
    for (const auto& [group, count] : groups) REQUIRE(count == (group == ~u64{0} ? 6 : 4));
    for (const DrawnPatch& d : f.drawn) {
        REQUIRE(byKey.at(d.id.key()).inUse);
        for (PatchId a = d.id; a.level > 0;) REQUIRE(byKey.at((a = a.parent()).key()).inUse);
    }
}

TEST_CASE("terrain benchmark (run with --no-skip)" * doctest::skip()) {
    using Clock = std::chrono::steady_clock;
    const auto ms = [](Clock::time_point from) {
        return std::chrono::duration<f64, std::milli>(Clock::now() - from).count();
    };
    const WavePlanet planet{1.5e6, 1.0e6, 0.5}; // 21 octaves of sines, not the game's noise
    constexpr u32 cells = 64, maxLevel = 17;    // 0.28 m between vertices

    auto t = Clock::now();
    const auto errors = estimateLevelErrors(planet, {cells}, maxLevel);
    MESSAGE("level errors: ", ms(t), " ms");
    const PatchMesher mesher(planet, {cells}, errors);
    for (const u8 level : {u8{0}, u8{8}, u8{17}}) {
        t = Clock::now();
        for (u32 k = 0; k < 20; ++k) (void)mesher.build({2, level, level ? k : 0, 0}, 0, {});
        MESSAGE("build a patch at level ", int{level}, ": ", ms(t) / 20, " ms");
    }

    // Selection alone: every patch is instantly ready, with the planet's true elevation bounds near the camera.
    struct Instant final : ResidentPatches {
        const WavePlanet& planet;
        explicit Instant(const WavePlanet& p) : planet(p) {}
        std::optional<Elevations> find(const PatchId& id) const override {
            const auto e = static_cast<f32>(planet.elevation(patchDirection(id, 1, 1, 2), 0));
            return Elevations{e, e};
        }
    } instant{planet};
    for (const f64 height : {3.0e6, 1.0e4, 2.0}) {
        LodSelector lod(planet.desc(), errors, {.maxLevel = maxLevel});
        const dvec3 d = glm::normalize(dvec3(1, 0.4, 0.3));
        LodView view{d * (planet.desc().radius + planet.elevation(d, 0) + height), kPixels};
        for (int i = 0; i < 60; ++i) (void)lod.update(view, instant, 1.0);
        t = Clock::now();
        for (int i = 0; i < 200; ++i) (void)lod.update(view, instant, 0.016);
        const f64 each = ms(t) / 200;
        const LodFrame& f = lod.update(view, instant, 0.016);
        const auto visible =
            std::count_if(f.drawn.begin(), f.drawn.end(), [](const DrawnPatch& p) { return p.aboveHorizon; });
        MESSAGE("camera ", height, " m up: select in ", each, " ms; ", f.drawn.size(), " patches drawn, ", visible,
                " above the horizon, ", static_cast<f64>(visible) * 2 * cells * cells / 1e6,
                " M triangles before frustum culling");
    }
}
