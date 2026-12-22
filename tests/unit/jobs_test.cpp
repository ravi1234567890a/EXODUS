#include "assets/asset_cache.h"
#include "assets/material_def.h"
#include "assets/texture_data.h"
#include "jobs/jobs.h"

#include <doctest.h>

#include <atomic>
#include <numeric>

using namespace exo;

TEST_CASE("jobs: every job runs once, from any thread") {
    JobSystem jobs(4);
    std::atomic<int> sum{0};
    JobCounter done;
    for (int i = 1; i <= 1000; ++i)
        jobs.submit(static_cast<JobPriority>(i % 3), done, [&sum, i] { sum += i; });
    jobs.wait(done);
    CHECK(sum == 500500);
}

TEST_CASE("jobs: waiting inside jobs cannot deadlock, even with one worker") {
    JobSystem jobs(1);
    std::atomic<int> leaves{0};
    JobCounter outer;
    for (int i = 0; i < 8; ++i)
        jobs.submit(JobPriority::Streaming, outer, [&] {
            JobCounter inner;
            for (int j = 0; j < 8; ++j) jobs.submit(JobPriority::Streaming, inner, [&] { ++leaves; });
            jobs.wait(inner);
        });
    jobs.wait(outer);
    CHECK(leaves == 64);
}

TEST_CASE("jobs: streaming never takes every worker, so frame work still runs") {
    JobSystem jobs(4);
    std::atomic<bool> release{false};
    std::atomic<int> running{0};
    JobCounter slow;
    for (int i = 0; i < 16; ++i)
        jobs.submit(JobPriority::Streaming, slow, [&] {
            ++running;
            while (!release) std::this_thread::yield();
        });
    while (running < 3) std::this_thread::yield();
    std::atomic<bool> frameRan{false};
    jobs.submit(JobPriority::Frame, [&] { frameRan = true; });
    while (!frameRan) std::this_thread::yield(); // hangs if the rule is broken
    CHECK(running == 3);
    release = true;
    jobs.wait(slow);
}

TEST_CASE("jobs: parallelFor covers the range exactly once") {
    JobSystem jobs(3);
    for (u32 count : {0u, 1u, 63u, 64u, 65u, 10000u}) {
        std::vector<std::atomic<int>> hits(count);
        jobs.parallelFor(count, 64, [&](u32 begin, u32 end) {
            REQUIRE(end <= count);
            for (u32 i = begin; i < end; ++i) ++hits[i];
        });
        for (auto& h : hits) REQUIRE(h == 1);
    }
}

TEST_CASE("jobs: the destructor finishes queued work") {
    std::atomic<int> ran{0};
    {
        JobSystem jobs(2);
        for (int i = 0; i < 200; ++i) jobs.submit(JobPriority::Streaming, [&] { ++ran; });
    }
    CHECK(ran == 200);
}

TEST_CASE("asset cache: loads once, reports failure, ignores results released while loading") {
    JobSystem jobs(2);
    std::atomic<int> loads{0};
    std::atomic<bool> gate{false};
    AssetCache<std::string> cache(jobs, [&](const std::string& path) -> Result<std::string> {
        ++loads;
        while (!gate) std::this_thread::yield();
        if (path == "bad") return Error{"bad asset (expected in this test)"};
        return "data:" + path;
    });
    const auto a = cache.request("a");
    CHECK(cache.request("a") == a);
    const auto bad = cache.request("bad");
    const auto dropped = cache.request("dropped");
    CHECK(cache.state(a) == AssetState::Loading);
    cache.release(dropped);
    gate = true;
    cache.waitAll();
    CHECK(cache.takeCompleted().size() == 2);
    CHECK(loads == 3);
    REQUIRE(cache.get(a));
    CHECK(*cache.get(a) == "data:a");
    CHECK(cache.state(bad) == AssetState::Failed);
    cache.dropData(a);
    CHECK_FALSE(cache.get(a));
    CHECK(cache.state(a) == AssetState::Ready);
}

TEST_CASE("texture data: damaged files are rejected") {
    TextureData t;
    t.format = Format::BC7Srgb;
    t.levels = {{0, 64, 8, 8}, {64, 16, 4, 4}, {80, 16, 2, 2}, {96, 16, 1, 1}};
    t.bytes.resize(112);
    CHECK(t.validate().ok());
    t.bytes.resize(111);
    CHECK_FALSE(t.validate().ok());
    t.bytes.resize(112);
    t.levels[1].offset = ~size_t{0} - 4; // offset + size would wrap around
    CHECK_FALSE(t.validate().ok());
    t.levels = {{0, 64, 8, 8}, {64, 16, 2, 2}};
    CHECK_FALSE(t.validate().ok());
}

TEST_CASE("materials: parse and reject typos") {
    auto c = Config::parse("[material]\nroughness = 0.5\ntile_metres = 2\n[textures]\nnormal = a/n.ktx2\n");
    auto m = MaterialDef::fromConfig(*c);
    REQUIRE(m.ok());
    CHECK(m->roughness == 0.5f);
    CHECK(m->normalTexture == "a/n.ktx2");
    c->set("material.rougness", "1");
    CHECK_FALSE(MaterialDef::fromConfig(*c).ok());
}
