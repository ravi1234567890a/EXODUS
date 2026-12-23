#include "assets/ktx2.h"
#include "assets/material_def.h"
#include "core/file.h"

#include <doctest.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <tuple>

using namespace exo;

namespace {

template <typename T> void put(std::vector<u8>& bytes, size_t offset, T value) {
    std::memcpy(bytes.data() + offset, &value, sizeof(T));
}

// An 8x4 BC4 texture: levels of 16, 8, 8 and 8 bytes, filled with 1, 2, 3 and 4, smallest first in the file.
std::vector<u8> sampleFile() {
    constexpr size_t kData = 80 + 4 * 24;
    std::vector<u8> f(kData + 40);
    const u8 identifier[] = {0xAB, 'K', 'T', 'X', ' ', '2', '0', 0xBB, '\r', '\n', 0x1A, '\n'};
    std::copy(std::begin(identifier), std::end(identifier), f.begin());
    const u32 header[] = {139, 1, 8, 4, 0, 0, 1, 4, 0};
    std::memcpy(f.data() + 12, header, sizeof(header));
    const u64 offsets[] = {kData + 24, kData + 16, kData + 8, kData}, sizes[] = {16, 8, 8, 8};
    for (size_t i = 0; i < 4; ++i) {
        put(f, 80 + i * 24, offsets[i]);
        put(f, 88 + i * 24, sizes[i]);
        put(f, 96 + i * 24, sizes[i]);
        std::fill_n(f.begin() + static_cast<std::ptrdiff_t>(offsets[i]), sizes[i], static_cast<u8>(i + 1));
    }
    return f;
}

} // namespace

TEST_CASE("ktx2: levels come out largest first with their own data") {
    auto t = parseKtx2(sampleFile());
    REQUIRE(t.ok());
    CHECK(t->validate().ok());
    CHECK(t->format == Format::BC4Unorm);
    REQUIRE(t->levels.size() == 4);
    CHECK(t->levels[0].width == 8);
    CHECK(t->levels[0].height == 4);
    CHECK(t->levels[3].width == 1);
    for (size_t i = 0; i < 4; ++i) {
        const auto& l = t->levels[i];
        for (size_t b = 0; b < l.size; ++b) CHECK(t->bytes[l.offset + b] == i + 1);
    }
}

TEST_CASE("ktx2: unsupported and damaged files are rejected") {
    const auto good = sampleFile();
    const auto rejects = [&](size_t offset, auto value) {
        auto bad = good;
        put(bad, offset, value);
        return !parseKtx2(bad).ok();
    };
    CHECK(rejects(0, u8{0}));         // identifier
    CHECK(rejects(12, u32{0}));       // format
    CHECK(rejects(20, u32{0}));       // width
    CHECK(rejects(20, ~u32{0}));      // absurd width
    CHECK(rejects(28, u32{2}));       // volume
    CHECK(rejects(32, u32{2}));       // array
    CHECK(rejects(36, u32{6}));       // cube
    CHECK(rejects(40, u32{0}));       // no mips
    CHECK(rejects(40, u32{3}));       // incomplete chain
    CHECK(rejects(40, ~u32{0}));      // index far larger than the file
    CHECK(rejects(44, u32{2}));       // zstd
    CHECK(rejects(80, ~u64{0} - 4));  // offset + size would wrap around
    CHECK(rejects(88, u64{8}));       // wrong level size
    for (size_t size = 0; size < good.size(); ++size)
        CHECK_FALSE(parseKtx2(std::span(good).first(size)).ok());
}

TEST_CASE("ktx2: loading from disk can stop at a smaller size") {
    const std::string path = (std::filesystem::temp_directory_path() / "exodus_ktx2_test.ktx2").string();
    REQUIRE(writeFileAtomic(path, sampleFile()).ok());
    auto all = loadKtx2(path);
    REQUIRE(all.ok());
    CHECK(all->bytes == parseKtx2(sampleFile())->bytes);
    for (const auto& [maxSize, width, levels] : {std::tuple{8u, 8u, 4u}, {7u, 4u, 3u}, {4u, 4u, 3u}, {1u, 1u, 1u}, {0u, 1u, 1u}}) {
        auto t = loadKtx2(path, maxSize);
        REQUIRE(t.ok());
        CHECK(t->validate().ok());
        CHECK(t->levels[0].width == width);
        CHECK(t->levels.size() == levels);
        CHECK(t->bytes.back() == 4);
        CHECK(t->bytes.front() == 5 - levels);
    }
    registerKtx2Loader();
    CHECK(loadTexture(path).ok());
    std::filesystem::remove(path);
    CHECK_FALSE(loadKtx2(path).ok());
}

TEST_CASE("material: cut-out and two-sided settings") {
    const auto leaf = MaterialDef::fromConfig(*Config::parse("[material]\nalpha_cutoff = 0.5\ntwo_sided = true\n"));
    REQUIRE(leaf.ok());
    CHECK(leaf->alphaCutoff == 0.5f);
    CHECK(leaf->twoSided);
    const auto plain = MaterialDef::fromConfig(*Config::parse("[material]\n"));
    CHECK(plain->alphaCutoff == 0.0f);
    CHECK_FALSE(plain->twoSided);
    CHECK_FALSE(MaterialDef::fromConfig(*Config::parse("[material]\nalpha_cutoff = 2\n")).ok());
}
