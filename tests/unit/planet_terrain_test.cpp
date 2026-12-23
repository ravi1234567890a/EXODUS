#include "landscape/planet_terrain.h"
#include "planet/earthlike.h"

#include <doctest.h>

#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <set>
#include <thread>
#include <unordered_map>

using namespace exo;
using namespace exo::landscape;

// The whole CPU path of a real planet: surface, meshes, level selection and streaming on worker threads.
namespace {

constexpr u32 kCells = 8;
constexpr f64 kPixels = 1385.0; // 1600 pixels high, 60 degree field of view
const PlanetTerrainSettings kSettings{.mesh = {kCells}, .lod = {.pixelError = 8, .maxLevel = 14}};

std::shared_ptr<const PlanetSurface> planet() {
    static const auto p = std::make_shared<planet::EarthlikeSurface>(planet::EarthlikeRecipe{.seed = Seed{7}});
    return p;
}

terrain::LodView above(const dvec3& towards, f64 height) {
    const dvec3 d = glm::normalize(towards);
    return {d * (planet()->desc().radius + planet()->elevation(d, 0) + height), kPixels};
}

std::shared_ptr<const PlanetSurface> testSurface() { return planet(); }

struct Rig {
    JobSystem jobs;
    streaming::JobSystemExecutor executor{jobs};
    streaming::Scheduler scheduler;
    PlanetTerrain terrain;

    explicit Rig(u32 workers, size_t budget = size_t{1} << 30, const PlanetTerrainSettings& settings = kSettings)
        : jobs(workers), scheduler(executor, {.memoryBudget = budget, .maxJobs = 64}),
          terrain(planet(), scheduler, settings) {}

    const terrain::LodFrame& frame(const terrain::LodView& view, f64 dt = 1.0 / 60) {
        const terrain::LodFrame& f = terrain.update(view, dt);
        scheduler.update();
        return f;
    }
    // Until nothing more arrives and nothing changes any more. Returns whether that happened.
    bool settle(const terrain::LodView& view) {
        u32 quiet = 0;
        for (u32 i = 0; i < 20000 && quiet < 30; ++i) {
            frame(view, 1.0);
            quiet = scheduler.idle() ? quiet + 1 : 0;
            if (!scheduler.idle()) std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
        return quiet == 30;
    }
};

struct DirectionHash {
    size_t operator()(const dvec3& d) const {
        return mix64(std::bit_cast<u64>(d.x) ^ mix64(std::bit_cast<u64>(d.y) ^ mix64(std::bit_cast<u64>(d.z))));
    }
};

// Patches must cover the planet once, all be there, and place every shared border point alike. Where a patch lies
// against a coarser one, its extra points must sit on the coarser edge. Returns the widest gap in metres, divided by
// the size of the patch: positions are stored in single precision.
f64 worstGap(const PlanetTerrain& t, const terrain::LodFrame& f, const dvec3& camera) {
    struct Border {
        dvec3 position;
        f64 size;
    };
    std::unordered_map<dvec3, Border, DirectionHash> seen;
    f64 worst = 0, area = 0;
    for (const terrain::DrawnPatch& d : f.drawn) {
        area += std::ldexp(1.0, -2 * d.id.level);
        const auto patch = t.patch(d.id);
        REQUIRE(patch != nullptr);
        const f64 size = t.surface().desc().radius * terrain::maxPatchDiameter(d.id.level);
        const auto at = [&](u32 i, u32 j) {
            const TerrainVertex& v = patch->vertices[j * (kCells + 1) + i];
            const dvec3 p = patch->origin + dvec3(v.position);
            const f32 blend =
                terrain::morphFactor(f.morph, d, i, j, kCells, static_cast<f32>(glm::distance(p, camera)), v.elevation);
            return p + dvec3(v.morphOffset) * f64{blend};
        };
        for (u32 edge = 0; edge < 4; ++edge)
            for (u32 k = 0; k <= kCells; ++k) {
                const auto point = [&](u32 a) {
                    return edge < 2 ? uvec2(edge == 0 ? 0 : kCells, a) : uvec2(a, edge == 2 ? 0 : kCells);
                };
                const uvec2 g = point(k);
                const dvec3 p = at(g.x, g.y);
                const auto [it, isNew] = seen.try_emplace(patchDirection(d.id, g.x, g.y, kCells), Border{p, size});
                if (!isNew)
                    worst = std::max(worst, glm::distance(it->second.position, p) / std::max(size, it->second.size));
                if (k % 2 == 1 && d.edges[edge].lo == 1 && d.edges[edge].hi == 1) {
                    const uvec2 a = point(k - 1), b = point(k + 1);
                    worst = std::max(worst, glm::distance(0.5 * (at(a.x, a.y) + at(b.x, b.y)), p) / size);
                }
            }
    }
    REQUIRE(area == 6.0);
    return worst;
}

} // namespace

TEST_CASE("planet terrain: a dive from orbit to the ground has no cracks or holes while patches stream in") {
    Rig rig(3);
    const dvec3 start(1, 1, 1.05); // beside a cube corner, where three faces meet
    bool started = false;
    f64 worst = 0;
    u32 checked = 0;
    for (u32 i = 0; i < 300; ++i) {
        const f64 t = i / 299.0;
        const terrain::LodView view = above(start - dvec3(0, 0, 0.1 * t), 3e6 * std::pow(1e-6, t));
        const terrain::LodFrame& f = rig.frame(view);
        started = started || !f.drawn.empty();
        if (started && i % 5 == 0) worst = std::max(worst, worstGap(rig.terrain, f, view.position)), ++checked;
        std::this_thread::sleep_for(std::chrono::milliseconds(1)); // let some work arrive, but not all
    }
    CHECK(checked > 30);
    CHECK(worst < 1e-6);
    CHECK(rig.scheduler.stats().failures == 0);
    CHECK(rig.scheduler.stats().estimateOverruns == 0);
}

TEST_CASE("planet terrain: the height of the drawn ground is known, coarse or fine") {
    Rig rig(2);
    CHECK_FALSE(rig.terrain.drawnElevation({0, 1, 0}));
    const dvec3 towards = glm::normalize(dvec3(0.3, 0.5, -1));
    const terrain::LodView view = above(towards, 2.0);
    const f64 truth = testSurface()->elevation(towards, 0.0);

    // The first picture has the six faces only, whose ground is nowhere near the true one. A camera has to know that.
    while (rig.frame(view).drawn.empty()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    const auto coarse = rig.terrain.drawnElevation(towards);
    REQUIRE(coarse);
    CHECK(std::abs(*coarse - truth) > 100.0);

    REQUIRE(rig.settle(view));
    const auto fine = rig.terrain.drawnElevation(towards);
    REQUIRE(fine);
    MESSAGE("drawn ground against true ground: ", *coarse - truth, " m coarse, ", *fine - truth, " m fine");
    CHECK(std::abs(*fine - truth) < 5.0);
}

TEST_CASE("planet terrain: once settled, the ground depends only on the planet and the view") {
    const terrain::LodView view = above(dvec3(0.3, 0.5, -1), 2.0);
    Rig one(1), three(3);
    // The second arrives by another route.
    for (u32 i = 0; i < 20; ++i) (void)three.frame(above(dvec3(0.3, 0.5 - 0.02 * i, -1), 1e4));
    REQUIRE(one.settle(view));
    REQUIRE(three.settle(view));
    const terrain::LodFrame &a = one.frame(view), &b = three.frame(view);
    CHECK(worstGap(one.terrain, a, view.position) < 1e-6);
    REQUIRE(a.drawn.size() == b.drawn.size());
    u32 finest = 0, differences = 0;
    for (size_t i = 0; i < a.drawn.size(); ++i) {
        REQUIRE(a.drawn[i].id == b.drawn[i].id);
        finest = std::max<u32>(finest, a.drawn[i].id.level);
        const auto p = one.terrain.patch(a.drawn[i].id), q = three.terrain.patch(b.drawn[i].id);
        REQUIRE(p->vertices.size() == q->vertices.size());
        differences += p->origin != q->origin ||
                       std::memcmp(p->vertices.data(), q->vertices.data(), p->vertices.size() * sizeof(TerrainVertex));
    }
    CHECK(differences == 0);
    CHECK(finest == kSettings.lod.maxLevel);

    // What gameplay stands on is what is drawn, to within the error of the level. That error is the 99th percentile
    // over the whole planet, so a few cliffs exceed it.
    const PlanetSurface& surface = one.terrain.surface();
    f64 worst = 0;
    u32 points = 0, outside = 0;
    for (const terrain::DrawnPatch& d : a.drawn) {
        const auto p = one.terrain.patch(d.id);
        for (u32 j = 1; j < kCells; j += 3) {
            const dvec3 direction = patchDirection(d.id, j, j, kCells);
            const f64 drawn = p->vertices[j * (kCells + 1) + j].elevation;
            const f64 error = std::abs(drawn - surface.elevation(direction, 0)) / p->geometricError;
            worst = std::max(worst, error);
            ++points;
            outside += error > 1;
        }
    }
    MESSAGE(outside, " of ", points, " heights exceed their level's error, at worst ", worst, " times");
    CHECK(outside < points / 50);
}

TEST_CASE("planet terrain: a small memory budget costs detail, not coverage") {
    const terrain::LodView view = above(dvec3(-0.4, 0.2, 1), 2.0);
    Rig full(3);
    REQUIRE(full.settle(view));
    const size_t needed = full.terrain.stats().residentBytes;
    Rig small(3, needed / 2);
    REQUIRE(small.settle(view));
    const terrain::LodFrame& f = small.frame(view);
    CHECK(worstGap(small.terrain, f, view.position) < 1e-6);
    CHECK(small.terrain.stats().refused > 0);
    CHECK(small.scheduler.stats().residentBytes <= needed / 2);
    CHECK(f.drawn.size() < full.frame(view).drawn.size());
}

TEST_CASE("planet terrain: uploaded patches leave system memory and are removed exactly once") {
    struct Sink final : PatchSink {
        std::set<u64> held;
        u64 next = 1;
        size_t capacity = 400;
        u32 refused = 0, wrong = 0;
        std::optional<u64> upload(const TerrainPatch& p) override {
            wrong += p.vertices.size() != terrain::patchVertexCount(kCells);
            if (held.size() == capacity) return ++refused, std::nullopt;
            held.insert(next);
            return next++;
        }
        void remove(u64 handle) override { wrong += held.erase(handle) != 1; }
        size_t bytesPerPatch() const override { return 1000; }
    } sink;
    {
        PlanetTerrainSettings settings = kSettings;
        settings.sink = &sink;
        Rig rig(3, size_t{1} << 30, settings);
        const terrain::LodView low = above(dvec3(0.3, 0.5, -1), 2.0);
        REQUIRE(rig.settle(low)); // wants more than the sink holds
        CHECK(sink.refused > 0);
        sink.capacity = 1u << 20;
        REQUIRE(rig.settle(low));
        const terrain::LodFrame& f = rig.frame(low);
        f64 area = 0;
        u32 finest = 0, wrongHandles = 0;
        size_t verticesKept = 0;
        for (const terrain::DrawnPatch& d : f.drawn) {
            area += std::ldexp(1.0, -2 * d.id.level);
            finest = std::max<u32>(finest, d.id.level);
            wrongHandles += !sink.held.contains(rig.terrain.uploaded(d.id));
            verticesKept += rig.terrain.patch(d.id)->vertices.size();
        }
        CHECK(area == 6.0);
        CHECK(finest == kSettings.lod.maxLevel);
        CHECK(wrongHandles == 0);
        CHECK(verticesKept == 0);
        CHECK(rig.terrain.stats().residentBytes == sink.held.size() * 1000);
    }
    CHECK(sink.held.empty());
    CHECK(sink.wrong == 0);
}

TEST_CASE("planet terrain: a destroyed planet asks for nothing more, and its patches can be released") {
    JobSystem jobs(2);
    streaming::JobSystemExecutor executor{jobs};
    streaming::Scheduler scheduler(executor, {.cacheUpdates = 20});
    {
        PlanetTerrain terrain(testSurface(), scheduler, kSettings);
        const terrain::LodView view = above(dvec3(0.3, 0.5, -1), 1e4);
        for (u32 i = 0; i < 2000 && terrain.stats().resident < 100; ++i) {
            (void)terrain.update(view, 1.0);
            scheduler.update();
            std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
        REQUIRE(terrain.stats().resident >= 100);
    }
    for (u32 i = 0; i < 100 || !scheduler.idle(); ++i) {
        scheduler.update();
        std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    CHECK(scheduler.stats().residentBytes == 0);
}

TEST_CASE("planet terrain benchmark (run with --no-skip)" * doctest::skip()) {
    using Clock = std::chrono::steady_clock;
    const auto seconds = [](Clock::time_point from) { return std::chrono::duration<f64>(Clock::now() - from).count(); };
    auto t = Clock::now();
    Rig rig(0, size_t{1} << 30, {.mesh = {64}, .lod = {.maxLevel = 17}});
    MESSAGE("start: ", seconds(t), " s, ", rig.jobs.workerCount(), " workers");
    for (const f64 height : {3.0e6, 1.0e4, 2.0}) {
        const terrain::LodView view = above(dvec3(0.3, 0.5, -1), height);
        t = Clock::now();
        REQUIRE(rig.settle(view));
        const streaming::LayerStats s = rig.terrain.stats();
        MESSAGE("jump to ", height, " m: ", seconds(t), " s; ", rig.frame(view).drawn.size(), " drawn, ", s.resident,
                " resident, ", s.residentBytes >> 20, " MiB, ", s.refused, " refused");
    }
}
