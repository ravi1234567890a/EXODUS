#include "core/config.h"
#include "core/file.h"
#include "core/handle.h"
#include "core/memory.h"
#include "core/pixel_format.h"
#include "core/profiler.h"

#include <doctest.h>

#include <filesystem>

using namespace exo;

TEST_CASE("handles: stale handles are rejected after reuse") {
    struct Tag;
    HandlePool<int, Tag> pool;
    CHECK_FALSE(pool.get({}));
    const auto a = pool.insert(1);
    CHECK(pool.remove(a) == 1);
    const auto b = pool.insert(2);
    CHECK(b.index == a.index);
    CHECK_FALSE(pool.get(a));
    CHECK(*pool.get(b) == 2);
    bool found = true;
    pool.remove(a, &found);
    CHECK_FALSE(found);
    CHECK(pool.size() == 1);
}

TEST_CASE("config: parse, defaults, bad values, round trip") {
    auto c = Config::parse("top = 1\r\n# note\n[a]\nx = 2.5 # trailing\nflag=off\ncolor = 1 0.5 0\nbad = 12abc\n");
    REQUIRE(c.ok());
    CHECK(c->getInt("top", 0) == 1);
    CHECK(c->getFloat("a.x", 0) == 2.5);
    CHECK_FALSE(c->getBool("a.flag", true));
    CHECK(c->getVec3("a.color", vec3(0)) == vec3(1, 0.5f, 0));
    CHECK(c->getInt("a.bad", 7) == 7);
    CHECK(c->getInt("missing", 9) == 9);
    auto again = Config::parse(c->toString());
    REQUIRE(again.ok());
    CHECK(again->values() == c->values());
    CHECK(Config::parse("a = 1\nnonsense\n").error().find("line 2") != std::string::npos);
    CHECK_FALSE(Config::parse("[open\n").ok());
}

TEST_CASE("files: atomic replace, and a clear error for a missing file") {
    const std::string dir = (std::filesystem::temp_directory_path() / "exodus_test_files").string();
    const std::string path = dir + "/sub/a.txt";
    REQUIRE(writeFileAtomic(path, "first").ok());
    REQUIRE(writeFileAtomic(path, "second").ok());
    auto text = readTextFile(path);
    REQUIRE(text.ok());
    CHECK(*text == "second");
    CHECK_FALSE(std::filesystem::exists(path + ".tmp"));
    CHECK(readFile(dir + "/none").error().find("none") != std::string::npos);
    std::filesystem::remove_all(dir);
}

TEST_CASE("arena: alignment, reset and accounting") {
    const i64 before = memory::current(MemTag::Render);
    {
        LinearArena arena(1024, MemTag::Render);
        CHECK(memory::current(MemTag::Render) == before + 1024);
        arena.allocate(3, 1);
        CHECK(reinterpret_cast<uintptr_t>(arena.allocate(8, 64)) % 64 == 0);
        const auto zeroed = arena.allocateArray<int>(4);
        for (int v : zeroed) CHECK(v == 0);
        arena.reset();
        CHECK(arena.used() == 0);
        CHECK(arena.highWater() > 0);
    }
    CHECK(memory::current(MemTag::Render) == before);
    CHECK(memory::processResidentBytes() > 0);
}

TEST_CASE("frame statistics: 1% low is the mean of the slowest 1%") {
    FrameStats s;
    for (int i = 0; i < 198; ++i) s.add(10.0);
    s.add(40.0);
    s.add(60.0);
    const FrameSummary r = s.summarize();
    CHECK(r.frames == 200);
    CHECK(r.medianMs == 10.0);
    CHECK(r.maxMs == 60.0);
    CHECK(r.onePercentLowFps == doctest::Approx(20.0)); // (40 + 60) / 2 = 50 ms

    FrameStats window(3);
    for (f64 v : {100.0, 1.0, 1.0, 1.0}) window.add(v);
    CHECK(window.summarize().maxMs == 1.0);
}

TEST_CASE("formats: block sizes") {
    CHECK(levelBytes(Format::RGBA8Unorm, 5, 3) == 60);
    CHECK(levelBytes(Format::BC7Srgb, 5, 3) == 2 * 1 * 16);
    CHECK(levelBytes(Format::BC1Unorm, 1, 1) == 8);
}
