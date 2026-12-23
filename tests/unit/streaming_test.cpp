#include "core/random.h"
#include "streaming/hysteresis.h"
#include "streaming/scheduler.h"
#include "streaming/terrain_layer.h"

#include <doctest.h>

#include <algorithm>
#include <map>
#include <stdexcept>

using namespace exo;
using namespace exo::streaming;

namespace {

// Holds jobs until the test runs them, in any order it likes.
class ManualExecutor final : public Executor {
public:
    explicit ManualExecutor(u32 workers = 1000) : m_workers(workers) {}
    void submit(std::function<void()> work) override { pending.push_back(std::move(work)); }
    void wait() override {
        while (!pending.empty()) run(0);
    }
    [[nodiscard]] u32 workerCount() const override { return m_workers; }

    void run(size_t index) {
        const auto work = std::move(pending[index]);
        pending.erase(pending.begin() + static_cast<std::ptrdiff_t>(index));
        work();
    }
    std::vector<std::function<void()>> pending;

private:
    u32 m_workers;
};

struct Blob {
    u64 id = 0;
    u32 version = 0;
    f32 density = 0;
    u64 value = 0;
};

Blob makeBlob(const BuildInput& in) {
    Random random(Seed{in.id}.child("blob", in.version));
    u64 value = 0;
    for (int i = 0; i < 100; ++i) value ^= random.nextU64();
    return {in.id, in.version, in.cosmeticDensity, value};
}

LayerDesc<Blob> blobLayer(LayerRole role, size_t bytes = 100) {
    LayerDesc<Blob> desc;
    desc.name = "blobs";
    desc.role = role;
    desc.build = [](const BuildInput& in, const CancelToken& cancel) {
        return cancel.cancelled() ? nullptr : std::make_unique<Blob>(makeBlob(in));
    };
    desc.byteSize = [bytes](const Blob&) { return bytes; };
    return desc;
}

Request want(u64 id, f64 priority, u32 version = 1) { return {id, version, priority, 100}; }

void settle(Scheduler& scheduler, ManualExecutor& executor) {
    for (int i = 0; i < 1000; ++i) {
        scheduler.update();
        if (scheduler.idle()) return;
        executor.wait();
    }
    FAIL("scheduler never became idle");
}

} // namespace

TEST_CASE("streaming: the most important work starts first, and later work follows the camera") {
    ManualExecutor executor;
    std::vector<u64> built;
    LayerDesc<Blob> desc = blobLayer(LayerRole::Terrain);
    desc.build = [&](const BuildInput& in, const CancelToken&) {
        built.push_back(in.id);
        return std::make_unique<Blob>(makeBlob(in));
    };
    Scheduler scheduler(executor, {.maxJobs = 1});
    const auto layer = scheduler.addLayer(std::move(desc));

    scheduler.setWanted(layer, std::vector{want(1, 10), want(2, 30), want(3, 20)});
    scheduler.update();
    executor.wait();
    scheduler.setWanted(layer, std::vector{want(1, 99), want(2, 30), want(3, 20)}); // the camera turned to 1
    settle(scheduler, executor);
    CHECK(built == std::vector<u64>{2, 1, 3});
}

TEST_CASE("streaming: layer bias and missing boost rank content across layers") {
    ManualExecutor executor;
    std::vector<u64> built;
    const auto recording = [&](f64 bias, f64 boost) {
        LayerDesc<Blob> desc = blobLayer(LayerRole::Terrain);
        desc.priorityBias = bias;
        desc.missingBoost = boost;
        desc.build = [&](const BuildInput& in, const CancelToken&) {
            built.push_back(in.id);
            return std::make_unique<Blob>(makeBlob(in));
        };
        return desc;
    };
    Scheduler scheduler(executor, {.maxJobs = 1});
    const auto terrain = scheduler.addLayer(recording(0, 400));
    const auto scenery = scheduler.addLayer(recording(-60, 0));
    scheduler.setWanted(terrain, std::vector{want(1, 0)});
    settle(scheduler, executor);
    built.clear();

    // 1 only needs a rebuild and 2 has nothing to show yet; scenery 3 sits between them.
    scheduler.setWanted(terrain, std::vector{want(1, 0, 2), want(2, -300)});
    scheduler.setWanted(scenery, std::vector{want(3, 80)});
    settle(scheduler, executor);
    CHECK(built == std::vector<u64>{2, 3, 1});
}

TEST_CASE("streaming: a layer's job limit leaves room for other layers") {
    ManualExecutor executor;
    Scheduler scheduler(executor, {.maxJobs = 4});
    LayerDesc<Blob> desc = blobLayer(LayerRole::Cosmetic);
    desc.maxJobs = 1;
    const auto scenery = scheduler.addLayer(std::move(desc));
    const auto terrain = scheduler.addLayer(blobLayer(LayerRole::Terrain));
    scheduler.setWanted(scenery, std::vector{want(1, 100), want(2, 100), want(3, 100)});
    scheduler.setWanted(terrain, std::vector{want(1, 1), want(2, 1)});
    scheduler.update();
    CHECK(executor.pending.size() == 3); // one scenery job and both terrain jobs
    settle(scheduler, executor);
}

TEST_CASE("streaming: old content stays until its replacement is ready, and stale results are rejected") {
    ManualExecutor executor;
    Scheduler scheduler(executor);
    const auto layer = scheduler.addLayer(blobLayer(LayerRole::Terrain));
    scheduler.setWanted(layer, std::vector{want(7, 1, 1)});
    settle(scheduler, executor);
    CHECK(scheduler.find(layer, 7).upToDate);

    scheduler.setWanted(layer, std::vector{want(7, 1, 2)});
    scheduler.update(); // version 2 is now building
    scheduler.setWanted(layer, std::vector{want(7, 1, 3)});

    SUBCASE("version 2 finishes after version 3 was asked for") { executor.wait(); }
    SUBCASE("version 3 finishes first") {
        scheduler.update();
        REQUIRE(executor.pending.size() == 2);
        executor.run(1);
    }
    scheduler.update();
    const Resident<Blob> now = scheduler.find(layer, 7);
    REQUIRE(now);
    CHECK(now.content->version == now.version);
    CHECK(now.version != 2);

    settle(scheduler, executor);
    CHECK(scheduler.find(layer, 7).version == 3);
    CHECK(scheduler.find(layer, 7).upToDate);
}

TEST_CASE("streaming: a result that ignored its cancellation is still rejected") {
    ManualExecutor executor;
    LayerDesc<Blob> desc = blobLayer(LayerRole::Terrain);
    Scheduler* running = nullptr;
    Layer<Blob> layer;
    desc.build = [&](const BuildInput& in, const CancelToken&) {
        if (in.version == 1) { // the version is raised while the job runs, as another thread would
            running->setWanted(layer, std::vector{want(7, 1, 2)});
        }
        return std::make_unique<Blob>(makeBlob(in));
    };
    Scheduler scheduler(executor);
    running = &scheduler;
    layer = scheduler.addLayer(std::move(desc));
    scheduler.setWanted(layer, std::vector{want(7, 1, 1)});
    scheduler.update();
    executor.wait();
    scheduler.update();
    CHECK_FALSE(scheduler.find(layer, 7));
    CHECK(scheduler.stats().staleRejected == 1);
    settle(scheduler, executor);
    CHECK(scheduler.find(layer, 7).version == 2);
}

TEST_CASE("streaming: unwanted jobs are cancelled after a grace period") {
    ManualExecutor executor;
    int builds = 0;
    LayerDesc<Blob> desc = blobLayer(LayerRole::Terrain);
    desc.build = [&](const BuildInput& in, const CancelToken&) {
        ++builds;
        return std::make_unique<Blob>(makeBlob(in));
    };
    Scheduler scheduler(executor, {.cancelAfterUpdates = 2});
    const auto layer = scheduler.addLayer(std::move(desc));
    scheduler.setWanted(layer, std::vector{want(1, 1)});
    scheduler.update();
    scheduler.setWanted(layer, {});
    scheduler.update();
    scheduler.update();

    SUBCASE("wanted again in time: the same job carries on") {
        scheduler.setWanted(layer, std::vector{want(1, 1)});
        settle(scheduler, executor);
        CHECK(scheduler.stats().started == 1);
        CHECK(scheduler.stats().cancelled == 0);
        CHECK(scheduler.find(layer, 1).upToDate);
    }
    SUBCASE("left alone: cancelled before it does any work") {
        for (int i = 0; i < 3; ++i) scheduler.update();
        CHECK(scheduler.stats().cancelled == 1);
        CHECK(scheduler.stats().reservedBytes == 100); // still held until the job returns
        executor.wait();
        scheduler.update();
        CHECK(builds == 0);
        CHECK(scheduler.stats().reservedBytes == 0);
        CHECK(scheduler.idle());
    }
}

TEST_CASE("streaming: content that leaves and returns is not generated again") {
    ManualExecutor executor;
    Scheduler scheduler(executor, {.cacheUpdates = 50});
    const auto layer = scheduler.addLayer(blobLayer(LayerRole::Terrain));
    for (int i = 0; i < 20; ++i) {
        scheduler.setWanted(layer, i % 2 ? std::vector{want(1, 1)} : std::vector{want(1, 1), want(2, 1)});
        settle(scheduler, executor);
    }
    CHECK(scheduler.stats().started == 2);

    // It does go in the end, and its memory with it. A holder keeps its own copy alive.
    const Resident<Blob> held = scheduler.find(layer, 1);
    scheduler.setWanted(layer, {});
    for (int i = 0; i < 80; ++i) scheduler.update();
    CHECK_FALSE(scheduler.find(layer, 1));
    CHECK(scheduler.stats().residentBytes == 0);
    CHECK(held.content->id == 1);

    constexpr HysteresisBand near{300, 380};
    CHECK_FALSE(near.wanted(false, 340));
    CHECK(near.wanted(true, 340));
    CHECK_FALSE(near.wanted(true, 381));
}

TEST_CASE("streaming: memory goes to the most important requests, and never above the budget") {
    ManualExecutor executor;
    Scheduler scheduler(executor, {.memoryBudget = 1000});
    const auto layer = scheduler.addLayer(blobLayer(LayerRole::Terrain));
    std::vector<Request> requests;
    for (u64 i = 1; i <= 30; ++i) requests.push_back(want(i, static_cast<f64>(i)));

    const auto check = [&](u64 first, u64 last) {
        for (int i = 0; i < 100 && !(i > 0 && scheduler.idle()); ++i) {
            scheduler.update();
            CHECK(scheduler.stats().residentBytes + scheduler.stats().reservedBytes <= 1000);
            executor.wait();
        }
        CHECK(scheduler.idle());
        CHECK(scheduler.layerStats(layer).refused == 20);
        for (u64 id = first; id <= last; ++id) CHECK(scheduler.find(layer, id).upToDate);
    };
    scheduler.setWanted(layer, requests);
    check(21, 30);
    for (Request& r : requests) r.priority = -r.priority; // fly to the other side
    scheduler.setWanted(layer, requests);
    check(1, 10);
    CHECK(scheduler.stats().evicted == 10);
}

TEST_CASE("streaming: groups get memory as a whole or not at all") {
    ManualExecutor executor;
    Scheduler scheduler(executor, {.memoryBudget = 600});
    const auto layer = scheduler.addLayer(blobLayer(LayerRole::Terrain));
    std::vector<Request> requests;
    for (u64 i = 1; i <= 8; ++i) {
        requests.push_back(want(i, static_cast<f64>(i)));
        requests.back().group = i <= 4 ? 1 : 2;
    }
    scheduler.setWanted(layer, requests);
    settle(scheduler, executor);
    for (u64 i = 1; i <= 8; ++i) CHECK(static_cast<bool>(scheduler.find(layer, i)) == (i > 4));
}

TEST_CASE("streaming: content in use and gameplay content are never refused or evicted") {
    ManualExecutor executor;
    Scheduler scheduler(executor, {.memoryBudget = 500});
    const auto terrain = scheduler.addLayer(blobLayer(LayerRole::Terrain));
    const auto rocks = scheduler.addLayer(blobLayer(LayerRole::Gameplay));
    std::vector<Request> drawn;
    for (u64 i = 1; i <= 4; ++i) {
        drawn.push_back(want(i, -1000));
        drawn.back().inUse = true;
    }
    drawn.push_back(want(50, 1e9)); // important, but not in use
    scheduler.setWanted(terrain, drawn);
    scheduler.setWanted(rocks, std::vector{want(1, -1000), want(2, -1000)});
    settle(scheduler, executor);
    for (u64 i = 1; i <= 4; ++i) CHECK(scheduler.find(terrain, i).upToDate);
    for (u64 i = 1; i <= 2; ++i) CHECK(scheduler.find(rocks, i).upToDate);
    CHECK_FALSE(scheduler.find(terrain, 50));
    CHECK(scheduler.layerStats(terrain).refused == 1);
}

TEST_CASE("streaming: a full budget cannot block the replacement of the content that fills it") {
    ManualExecutor executor;
    Scheduler scheduler(executor, {.memoryBudget = 300});
    const auto layer = scheduler.addLayer(blobLayer(LayerRole::Terrain));
    for (u32 version = 1; version <= 2; ++version) {
        scheduler.setWanted(layer, std::vector{want(1, 1, version), want(2, 2, version), want(3, 3, version)});
        settle(scheduler, executor);
    }
    for (u64 i = 1; i <= 3; ++i) CHECK(scheduler.find(layer, i).version == 2);
    CHECK(scheduler.stats().budgetOvercommits > 0);
    CHECK(scheduler.stats().residentBytes == 300);
}

TEST_CASE("streaming: graphics quality changes cosmetic content only") {
    ManualExecutor executor;
    Scheduler scheduler(executor);
    const auto terrain = scheduler.addLayer(blobLayer(LayerRole::Terrain));
    const auto rocks = scheduler.addLayer(blobLayer(LayerRole::Gameplay));
    const auto grass = scheduler.addLayer(blobLayer(LayerRole::Cosmetic));
    for (const auto layer : {terrain, rocks, grass}) scheduler.setWanted(layer, std::vector{want(1, 1)});
    settle(scheduler, executor);
    const auto terrainBefore = scheduler.find(terrain, 1).content;
    const auto rocksBefore = scheduler.find(rocks, 1).content;

    scheduler.setCosmeticDensity(0.25f);
    settle(scheduler, executor);
    // In parentheses: Visual Studio cannot print a shared_ptr to an unprintable type.
    CHECK((scheduler.find(terrain, 1).content == terrainBefore));
    CHECK((scheduler.find(rocks, 1).content == rocksBefore));
    CHECK(rocksBefore->density == 1.0f);
    CHECK(scheduler.find(grass, 1).content->density == 0.25f);
}

TEST_CASE("streaming: failures are retried a few times and again for a new version") {
    ManualExecutor executor;
    int attempts = 0;
    LayerDesc<Blob> desc = blobLayer(LayerRole::Terrain);
    desc.build = [&](const BuildInput& in, const CancelToken&) -> std::unique_ptr<Blob> {
        ++attempts;
        if (in.version == 1) throw std::runtime_error("bad patch");
        return std::make_unique<Blob>(makeBlob(in));
    };
    Scheduler scheduler(executor, {.maxAttempts = 3});
    const auto layer = scheduler.addLayer(std::move(desc));
    scheduler.setWanted(layer, std::vector{want(1, 1, 1)});
    settle(scheduler, executor);
    CHECK(attempts == 3);
    CHECK(scheduler.layerStats(layer).failed == 1);
    CHECK(scheduler.stats().reservedBytes == 0);
    scheduler.setWanted(layer, std::vector{want(1, 1, 2)});
    settle(scheduler, executor);
    CHECK(scheduler.find(layer, 1).upToDate);
}

TEST_CASE("streaming: finished work is taken in over several updates") {
    ManualExecutor executor;
    Scheduler scheduler(executor, {.maxAcceptedBytesPerUpdate = 250});
    const auto layer = scheduler.addLayer(blobLayer(LayerRole::Terrain));
    std::vector<Request> requests;
    for (u64 i = 1; i <= 5; ++i) requests.push_back(want(i, 1));
    scheduler.setWanted(layer, requests);
    scheduler.update();
    executor.wait();
    for (const u32 expected : {2u, 4u, 5u}) {
        scheduler.update();
        CHECK(scheduler.layerStats(layer).resident == expected);
    }
}

// A camera path with version changes, run with a different job order each time.
TEST_CASE("streaming: the result does not depend on the order in which jobs finish") {
    using Snapshot = std::map<u64, std::pair<u32, u64>>;
    const auto fly = [](u64 orderSeed) {
        ManualExecutor executor;
        // Enough memory for 25 of the 41 items wanted at any moment.
        Scheduler scheduler(executor, {.memoryBudget = 2500, .maxJobs = 6, .cacheUpdates = 5});
        const auto layer = scheduler.addLayer(blobLayer(LayerRole::Terrain));
        Random order(Seed{orderSeed}.child("order"));
        std::vector<Snapshot> stops;
        for (u32 step = 0; step < 60; ++step) {
            const i64 camera = 100 + static_cast<i64>(step * 7 % 50);
            std::vector<Request> requests;
            for (i64 i = -20; i <= 20; ++i)
                requests.push_back(want(static_cast<u64>(camera + i), -static_cast<f64>(std::abs(i)), step / 9));
            scheduler.setWanted(layer, requests);
            for (u32 frame = 0; frame < 4; ++frame) {
                scheduler.update();
                for (u32 n = order.below(5); n > 0 && !executor.pending.empty(); --n)
                    executor.run(order.below(static_cast<u32>(executor.pending.size())));
            }
            if (step % 10 != 9) continue;
            while (!scheduler.idle()) { // the camera rests
                while (!executor.pending.empty()) executor.run(order.below(static_cast<u32>(executor.pending.size())));
                scheduler.update();
            }
            Snapshot snapshot;
            for (const Request& r : requests)
                if (const auto found = scheduler.find(layer, r.id); found.upToDate)
                    if (r.priority >= -12) snapshot[r.id] = {found.version, found.content->value};
            CHECK(snapshot.size() == 25);
            stops.push_back(std::move(snapshot));
        }
        return stops;
    };
    const auto reference = fly(0);
    CHECK(reference.size() == 6);
    for (u64 seed = 1; seed < 40; ++seed) CHECK(fly(seed) == reference);
}

TEST_CASE("streaming: real workers, a moving camera and shutdown with jobs still running") {
    JobSystem jobs(4);
    JobSystemExecutor executor(jobs);
    const i64 before = memory::current(MemTag::Terrain);
    {
        Scheduler scheduler(executor, {.memoryBudget = 6000});
        LayerDesc<Blob> desc = blobLayer(LayerRole::Terrain);
        desc.memTag = MemTag::Terrain;
        const auto layer = scheduler.addLayer(std::move(desc));
        std::vector<Request> requests;
        for (u32 step = 0; step < 300; ++step) {
            requests.clear();
            for (u64 i = 0; i < 60; ++i) requests.push_back(want(step + i, -static_cast<f64>(i), step / 50));
            scheduler.setWanted(layer, requests);
            scheduler.update();
        }
        while (!scheduler.idle()) {
            executor.wait();
            scheduler.update();
        }
        for (const Request& r : requests) {
            const auto found = scheduler.find(layer, r.id);
            REQUIRE(found.upToDate);
            CHECK(found.content->value == makeBlob({r.id, r.version, 1.0f}).value);
        }
        CHECK(memory::current(MemTag::Terrain) - before == static_cast<i64>(scheduler.stats().residentBytes));

        for (Request& r : requests) r.version = 1000;
        scheduler.setWanted(layer, requests);
        scheduler.update(); // jobs are running when the scheduler goes away
    }
    CHECK(memory::current(MemTag::Terrain) == before);
}

TEST_CASE("streaming: terrain patches go through the shared builder interface") {
    for (const PatchId id : {PatchId{0, 0, 0, 0}, PatchId{5, 24, (1u << 24) - 1, 12345}, PatchId{3, 7, 0, 127}})
        CHECK(PatchId::fromKey(id.key()) == id);

    struct Builder final : TerrainPatchBuilder {
        std::unique_ptr<TerrainPatch> build(const PatchId& id, u32 version, const CancelToken&) const override {
            auto patch = std::make_unique<TerrainPatch>();
            patch->id = id;
            patch->version = version;
            patch->vertices.resize(9);
            return patch;
        }
    };
    ManualExecutor executor;
    Scheduler scheduler(executor);
    const auto terrain = scheduler.addLayer(terrainLayer(std::make_shared<Builder>()));
    const PatchId id{4, 3, 5, 6};
    scheduler.setWanted(terrain, std::vector<Request>{{id.key(), 8, 1.0, 1000}});
    settle(scheduler, executor);
    const Resident<TerrainPatch> found = scheduler.find(terrain, id.key());
    REQUIRE(found.upToDate);
    CHECK(found.content->id == id);
    CHECK(found.content->version == 8);
    CHECK(scheduler.layerStats(terrain).residentBytes == sizeof(TerrainPatch) + 9 * sizeof(TerrainVertex));
}
