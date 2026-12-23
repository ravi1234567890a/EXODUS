#include "assets/model.h"
#include "core/file.h"

#include <doctest.h>

#include <cstring>
#include <filesystem>

using namespace exo;

namespace {

struct Writer {
    std::vector<u8> bytes;
    template <typename T> Writer& put(const T& value) {
        const size_t at = bytes.size();
        bytes.resize(at + sizeof(T));
        std::memcpy(bytes.data() + at, &value, sizeof(T));
        return *this;
    }
    Writer& text(const std::string& s) {
        put(static_cast<u32>(s.size()));
        bytes.insert(bytes.end(), s.begin(), s.end());
        return *this;
    }
};

// One variant "a" with two levels of one triangle each and the material "stone".
std::vector<u8> sampleFile(u32 lastIndex = 2, u32 material = 0) {
    Writer w;
    w.bytes = {'E', 'X', 'O', 'M'};
    w.put(u32{1}).put(u32{1}).put(u32{1}).text("stone");
    w.text("a").put(vec3(-1, 0, -1)).put(vec3(1, 2, 1)).put(u32{2});
    for (const f32 error : {0.0f, 0.5f}) {
        w.put(error).put(u32{3}).put(u32{3}).put(u32{1});
        w.put(ModelSubmesh{material, 0, 3});
        for (u32 i = 0; i < 3; ++i)
            w.put(ModelVertex{vec3(static_cast<f32>(i), 0, 0), 1, vec2(0.5f), 2, 0xFFFFFFFFu});
        w.put(u32{0}).put(u32{1}).put(lastIndex);
    }
    return w.bytes;
}

} // namespace

TEST_CASE("model: a file reads back as written") {
    auto m = parseModel(sampleFile());
    REQUIRE(m.ok());
    REQUIRE(m->materials == std::vector<std::string>{"stone"});
    REQUIRE(m->variants.size() == 1);
    const ModelVariant& v = m->variants[0];
    CHECK(v.name == "a");
    CHECK(v.boundsMax == vec3(1, 2, 1));
    REQUIRE(v.lods.size() == 2);
    CHECK(v.lods[1].error == 0.5f);
    CHECK(v.lods[1].indices == std::vector<u32>{0, 1, 2});
    CHECK(v.lods[1].vertices[2].position.x == 2.0f);
    CHECK(v.lods[1].submeshes[0].indexCount == 3);
}

TEST_CASE("model: the coarsest level within the allowed error is chosen") {
    auto m = parseModel(sampleFile());
    REQUIRE(m.ok());
    CHECK(selectLod(m->variants[0], 0.0f) == 0);
    CHECK(selectLod(m->variants[0], 0.4f) == 0);
    CHECK(selectLod(m->variants[0], 0.5f) == 1);
    CHECK(selectLod(m->variants[0], 100.0f) == 1);
}

TEST_CASE("model: damaged files are refused") {
    CHECK_FALSE(parseModel(sampleFile(3)).ok());    // index past the vertices
    CHECK_FALSE(parseModel(sampleFile(2, 1)).ok()); // material that does not exist
    const std::vector<u8> good = sampleFile();
    for (size_t size = 0; size < good.size(); ++size)
        CHECK_FALSE(parseModel(std::span(good).first(size)).ok());
    std::vector<u8> longer = good;
    longer.push_back(0);
    CHECK_FALSE(parseModel(longer).ok());
    // Huge counts must not turn into huge allocations.
    for (size_t at = 8; at + 4 <= good.size(); at += 4) {
        std::vector<u8> bad = good;
        const u32 huge = 0xFFFFFFFFu;
        std::memcpy(bad.data() + at, &huge, 4);
        (void)parseModel(bad);
    }
}

TEST_CASE("model: loads from disk and names the file in errors") {
    const auto path = (std::filesystem::temp_directory_path() / "exodus_model_test.emodel").string();
    REQUIRE(writeFileAtomic(path, std::span<const u8>(sampleFile())).ok());
    CHECK(loadModel(path).ok());
    REQUIRE(writeFileAtomic(path, std::string_view("nonsense")).ok());
    auto bad = loadModel(path);
    REQUIRE_FALSE(bad.ok());
    CHECK(bad.error().find(path) != std::string::npos);
    std::filesystem::remove(path);
}
