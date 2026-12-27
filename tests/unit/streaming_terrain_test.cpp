// The real terrain selector and mesher, connected through the scheduler.
#include "streaming/terrain_layer.h"
#include "terrain/lod.h"
#include "terrain/patch_mesher.h"
#include "terrain_test_surface.h"

#include <doctest.h>

#include <cmath>
#include <cstring>
#include <map>
#include <set>

using namespace exo;
using namespace exo::streaming;

namespace {

constexpr u32 kCells = 8;
constexpr u32 kMaxLevel = 14;
constexpr size_t kPatchBytes = sizeof(TerrainPatch) + terrain::patchVertexCount(kCells) * sizeof(TerrainVertex);

struct World {
    test::WavePlanet planet{1.5e6, 1.0e6, 50.0};
    std::vector<f64> errors = terrain::estimateLevelErrors(planet, {kCells}, kMaxLevel);
    std::shared_ptr<const terrain::PatchMesher> mesher =
        std::make_shared<terrain::PatchMesher>(planet, terrain::MeshSettings{kCells}, errors);

    [[nodiscard]] terrain::LodView view(const dvec3& direction, f64 height) const {
        const dvec3 d = glm::normalize(direction);
        return {d * (planet.desc().radius + planet.elevation(d, 0) + height), 1385.0};
    }
};
const World& world() {
    static const World w;
    return w;
}

// Runs jobs only when told to, in an order that depends on the seed.
class ShuffledExecutor final : public Executor {
public:
    explicit ShuffledExecutor(u64 seed) : m_random(Seed{seed}.child("job order")) {}
    void submit(std::function<void()> work) override { m_pending.push_back(std::move(work)); }
    void wait() override { runUpTo(~0u); }
    [[nodiscard]] u32 workerCount() const override { return 8; }
    void runSome(u32 most) { runUpTo(m_random.below(most + 1)); }

private:
    void runUpTo(u32 count) {
        for (; count > 0 && !m_pending.empty(); --count) {
            std::swap(m_pending[m_random.below(static_cast<u32>(m_pending.size()))], m_pending.back());
            const auto work = std::move(m_pending.back());
            m_pending.pop_back();
            work();
        }
    }
    Random m_random;
    std::vector<std::function<void()>> m_pending;
};

class StreamedTerrain final : public terrain::ResidentPatches {
public:
    StreamedTerrain(Executor& executor, const SchedulerConfig& config)
        : scheduler(executor, config), layer(scheduler.addLayer(terrainLayer(world().mesher))) {}

    std::optional<Elevations> find(const PatchId& id) const override {
        const Resident<TerrainPatch> patch = scheduler.find(layer, id.key());
        if (!patch) return {};
        return Elevations{patch.content->minElevation, patch.content->maxElevation};
    }

    // One frame. Checks what must hold in all of them.
    void frame(const terrain::LodView& view, f64 dt) {
        const terrain::LodFrame& f = lod.update(view, *this, dt);
        requests.clear();
        for (const terrain::PatchRequest& r : f.requests)
            requests.push_back({r.id.key(), version, r.priority, kPatchBytes, r.group, r.inUse});
        scheduler.setWanted(layer, requests);
        scheduler.update();

        drawn.clear();
        f64 area = 0; // of the six unit faces
        int missing = 0, overlaps = 0;
        for (const terrain::DrawnPatch& d : f.drawn) {
            drawn.insert(d.id.key());
            area += std::ldexp(1.0, -2 * d.id.level);
            missing += !find(d.id);
        }
        for (const terrain::DrawnPatch& d : f.drawn)
            for (PatchId a = d.id; a.level > 0;) overlaps += drawn.contains((a = a.parent()).key());
        started |= !f.drawn.empty();
        REQUIRE(area == (started ? 6.0 : 0.0));
        REQUIRE(missing == 0);
        REQUIRE(overlaps == 0);
        mostWanted = std::max(mostWanted, requests.size());
    }

    Scheduler scheduler;
    Layer<TerrainPatch> layer;
    terrain::LodSelector lod{world().planet.desc(), world().errors, {.pixelError = 8, .maxLevel = kMaxLevel}};
    std::vector<Request> requests;
    std::set<u64> drawn;
    u32 version = 1;
    size_t mostWanted = 0;
    bool started = false;
};

// Orbit to eye height for t = 0 to 1, moving sideways as well.
terrain::LodView descent(f64 t) {
    return world().view(dvec3(1, 0.2 + 0.3 * t, -0.3), 3.0e6 * std::pow(2.0 / 3.0e6, t));
}

} // namespace

TEST_CASE("streamed terrain: orbit to ground and back has no holes, with little memory and slow jobs") {
    // The flight asks for about 1500 patches at its peak. The smaller budget cannot even hold what is drawn.
    size_t budget = 0;
    SUBCASE("room for about half") { budget = 700; }
    SUBCASE("room for less than is drawn") { budget = 60; }
    ShuffledExecutor executor(1);
    StreamedTerrain terrain(executor, {.memoryBudget = budget * kPatchBytes, .cacheUpdates = 100000});
    for (int i = 0; i <= 600; ++i) {
        if (i % 150 == 149) ++terrain.version; // as if the ground had been edited everywhere
        terrain.frame(descent(1.0 - std::abs(i / 300.0 - 1.0)), 1.0 / 60);
        executor.runSome(12);
    }
    const SchedulerStats& stats = terrain.scheduler.stats();
    MESSAGE("most wanted ", terrain.mostWanted, ", built ", stats.accepted, ", evicted ", stats.evicted, ", stale ",
            stats.staleRejected, ", overcommits ", stats.budgetOvercommits);
    CHECK(terrain.started);
    CHECK(stats.evicted > 0);
    if (budget == 700) CHECK(stats.staleRejected + stats.cancelled > 0);
    CHECK(stats.estimateOverruns == 0);
}

TEST_CASE("streamed terrain: the settled result does not depend on the order in which jobs finish") {
    using Result = std::map<u64, std::vector<TerrainVertex>>;
    const auto fly = [](u64 seed) {
        ShuffledExecutor executor(seed);
        StreamedTerrain terrain(executor, {});
        for (int i = 0; i <= 60; ++i) {
            if (i == 40) ++terrain.version;
            terrain.frame(descent(i / 60.0), 1.0 / 60);
            executor.runSome(20);
        }
        int still = 0;
        for (int i = 0; i < 1000 && still < 5; ++i) { // the camera rests; fades last less than one step
            const auto before = terrain.drawn;
            executor.wait();
            terrain.frame(descent(1.0), 1.0);
            still = terrain.scheduler.idle() && terrain.drawn == before ? still + 1 : 0;
        }
        REQUIRE(still == 5);
        Result result;
        for (const u64 key : terrain.drawn) {
            const auto patch = terrain.scheduler.find(terrain.layer, key);
            REQUIRE(patch.upToDate);
            result[key] = patch.content->vertices;
        }
        return result;
    };
    const Result reference = fly(0);
    CHECK(reference.size() > 100);
    for (u64 seed = 1; seed < 8; ++seed) {
        const Result other = fly(seed);
        REQUIRE(other.size() == reference.size());
        int different = 0;
        for (const auto& [key, vertices] : reference) {
            const auto it = other.find(key);
            different += it == other.end() || it->second.size() != vertices.size() ||
                         std::memcmp(it->second.data(), vertices.data(), vertices.size() * sizeof(TerrainVertex)) != 0;
        }
        CHECK(different == 0);
    }
}

TEST_CASE("streamed terrain: the same flight on real workers") {
    JobSystem jobs(4);
    JobSystemExecutor executor(jobs);
    StreamedTerrain terrain(executor, {});
    for (int i = 0; i <= 200; ++i) terrain.frame(descent(1.0 - std::abs(i / 100.0 - 1.0)), 1.0 / 60);
    for (int i = 0; i < 1000 && !(terrain.started && terrain.scheduler.idle()); ++i) {
        executor.wait();
        terrain.frame(descent(0.0), 1.0);
    }
    CHECK(terrain.scheduler.idle());
    CHECK(terrain.started);
}
