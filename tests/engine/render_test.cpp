// Renderer code that needs no GPU.
#include "render/biome_materials.h"
#include "render/shadows.h"
#include "render/terrain_renderer.h"
#include "render/texture_streamer.h"

#include <doctest.h>

#include <cmath>
#include <numeric>

using namespace exo;
using namespace exo::render;

TEST_CASE("texture plan: everything small first, then detail where it is missed most") {
    const f64 bpt = 1.0;
    std::vector<TextureDemand> d(3);
    for (auto& t : d) t.full = 2048, t.bytesPerTexel = bpt;
    d[0].wanted = 2048, d[0].priority = 1.0f;
    d[1].wanted = 2048, d[1].priority = 0.1f;
    CHECK(planTextures(d, u64{1} << 40) == std::vector<u32>{2048, 2048, kSmallestTexture});
    CHECK(planTextures(d, 0) == std::vector<u32>(3, kSmallestTexture)); // the minimum is always given
    const u64 room = textureBytes(2048, bpt) + textureBytes(512, bpt) + textureBytes(kSmallestTexture, bpt);
    CHECK(planTextures(d, room) == std::vector<u32>{2048, 512, kSmallestTexture});

    // What is loaded stays if it fits, and goes if someone needs the memory.
    d[2].resident = 1024;
    CHECK(planTextures(d, u64{1} << 40)[2] == 1024);
    CHECK(planTextures(d, room)[2] == kSmallestTexture);

    d[0].full = 64; // smaller than the usual minimum
    CHECK(planTextures(d, u64{1} << 40)[0] == 64);
}

TEST_CASE("texture plan: never exceeds the budget") {
    Random random(Seed{9}.child("plans"));
    for (int n = 0; n < 300; ++n) {
        std::vector<TextureDemand> d(20);
        for (auto& t : d) {
            t.full = 128u << random.below(6);
            t.wanted = random.below(3) ? 1u << random.below(13) : 0;
            t.resident = random.below(2) ? std::min(t.full, 128u << random.below(6)) : 0;
            t.priority = static_cast<f32>(random.range(0, 1));
            t.bytesPerTexel = random.below(2) ? 1.0 : 0.5;
        }
        const u64 budget = u64{1} << (20 + random.below(8));
        const auto sizes = planTextures(d, budget);
        u64 used = 0;
        for (size_t i = 0; i < d.size(); ++i) {
            used += textureBytes(sizes[i], d[i].bytesPerTexel);
            REQUIRE(sizes[i] <= d[i].full);
        }
        REQUIRE(used <= budget);
    }
}

TEST_CASE("texture size follows distance") {
    CHECK(wantedTextureSize(2.0f, 1.0f, 1000.0f) == 2048);
    CHECK(wantedTextureSize(2.0f, 100.0f, 1000.0f) == 32);
    CHECK(wantedTextureSize(2.0f, 0.0f, 1000.0f) <= 32768);
}

TEST_CASE("terrain texture scale: whole repeats within the wrap length at every enlargement") {
    for (const f32 tile : {0.5f, 1.8f, 2.0f, 2.53f, 30.0f}) {
        const f64 repeats = terrainRepeatsPerMetre(tile);
        CHECK(std::abs(1.0 / repeats / tile - 1.0) < 0.07); // the size hardly changes
        for (f64 scale = 1; scale <= kLargestTextureScale; scale *= 4) {
            const f64 n = repeats / scale * kTextureWrap;
            CHECK(n == std::round(n));
        }
    }
}

TEST_CASE("cascades: cover the view, snap to texels and nest") {
    Camera camera;
    camera.position = dvec3(1.495978707e11, 12.0, -7.0);
    camera.orientation = glm::angleAxis(0.7, glm::normalize(dvec3(0.2, 1.0, 0.1)));
    const vec3 sun = glm::normalize(vec3(0.3f, 0.6f, -0.5f));
    const f32 aspect = 1.6f, distance = 4000.0f;
    shader::ShadowCascade c[4];
    computeCascades(camera, aspect, sun, distance, 2048, c);
    const auto place = [](const shader::ShadowCascade& s, vec3 p) {
        return vec3(glm::dot(s.row0, vec4(p, 1)), glm::dot(s.row1, vec4(p, 1)), glm::dot(s.row2, vec4(p, 1)));
    };
    const f32 tanY = std::tan(camera.verticalFov / 2), tanX = tanY * aspect;
    for (f32 depth = 0.2f; depth < distance; depth *= 1.3f)
        for (const vec2 corner : {vec2(-1, -1), vec2(1, -1), vec2(-1, 1), vec2(1, 1), vec2(0, 0)}) {
            const vec3 p(camera.orientation * dvec3(corner.x * tanX * depth, corner.y * tanY * depth, -depth));
            bool covered = false;
            for (const auto& s : c) {
                const vec3 q = place(s, p);
                const bool inside =
                    std::abs(q.x) <= 1.001f && std::abs(q.y) <= 1.001f && q.z >= -0.001f && q.z <= 1.001f;
                covered = covered || inside;
                if (inside)
                    for (const vec4& plane : s.planes)
                        CHECK(glm::dot(vec3(plane), p) + plane.w > -0.01f * s.texelMetres * 2048);
            }
            REQUIRE(covered);
        }
    CHECK(place(c[0], sun).z > place(c[0], vec3(0)).z); // nearer to the sun is greater
    for (int i = 0; i < 3; ++i) CHECK(c[i].texelMetres < c[i + 1].texelMetres);

    // Turning the camera keeps the texel size; moving it keeps texels in place on the ground.
    shader::ShadowCascade turned[4], moved[4];
    Camera other = camera;
    other.orientation = glm::angleAxis(1.9, dvec3(0, 1, 0));
    computeCascades(other, aspect, sun, distance, 2048, turned);
    CHECK(turned[1].texelMetres == doctest::Approx(c[1].texelMetres));
    other = camera;
    const dvec3 shift(3.21, 0.4, -1.7);
    other.position += shift;
    computeCascades(other, aspect, sun, distance, 2048, moved);
    const vec3 before = place(c[2], vec3(5, 5, 5)) * 1024.0f,
               after = place(moved[2], vec3(dvec3(5, 5, 5) - shift)) * 1024.0f;
    for (int i = 0; i < 2; ++i) CHECK(std::abs((after[i] - before[i]) - std::round(after[i] - before[i])) < 0.02f);
}

TEST_CASE("shadow distance grows with altitude in doublings") {
    CHECK(shadowDistanceAt(4000.0f, 10.0) == 4000.0f);
    CHECK(shadowDistanceAt(4000.0f, 1400.0) == 8000.0f);
    CHECK(shadowDistanceAt(4000.0f, 5000.0) == 16000.0f);
    CHECK(shadowDistanceAt(4000.0f, 1e9) == shadowDistanceAt(4000.0f, 1e8));
}

TEST_CASE("terrain packing: a patch keeps its strongest biomes and full weights") {
    TerrainPatch patch;
    for (u8 n = 0; n < 12; ++n) { // more biomes than a palette holds, later ones more often
        for (int repeat = 0; repeat <= n; ++repeat) {
            TerrainVertex v{};
            v.position = vec3(static_cast<f32>(n), 0, 0);
            v.normal = v.morphNormal = vec3(0, 1, 0);
            v.biomes[0] = static_cast<u8>(20 + n);
            v.biomes[1] = 31;
            v.weights[0] = 200;
            v.weights[1] = 55;
            patch.vertices.push_back(v);
        }
    }
    const PackedTerrainPatch p = packTerrainPatch(patch);
    CHECK(p.paletteSize == 8);
    CHECK(p.palette[0] == 31);
    for (u32 k = 0; k < 8; ++k) CHECK(p.palette[k] >= 24); // 20 to 23 were the rarest
    for (size_t i = 0; i < p.vertices.size(); ++i) {
        u32 sum = 0;
        f32 own = 0;
        for (int k = 0; k < 4; ++k) {
            const u32 weight = (p.vertices[i].weights >> (8 * k)) & 255;
            const u32 entry = (p.vertices[i].morphZBiomes >> (16 + 4 * k)) & 15;
            REQUIRE(entry < 8);
            sum += weight;
            if (p.palette[entry] == patch.vertices[i].biomes[0]) own += static_cast<f32>(weight);
        }
        CHECK(sum == 255);
        if (patch.vertices[i].biomes[0] >= 24) CHECK(own >= 200.0f);
    }
}

TEST_CASE("biome materials: the table must match the biomes exactly") {
    const std::vector<std::string> names = {"beach", "salt flat"};
    const auto parse = [&](const std::string& text) { return parseBiomeMaterials(*Config::parse(text), names); };
    const std::string beach = "[beach]\nflat = sand\nsteep = rock\nslope = 0.1 0.25\n";
    const std::string salt = "[salt flat]\nflat = mud\nsteep = rock\nslope = 0.2 0.3\n";
    auto good = parse(beach + salt);
    REQUIRE_MESSAGE(good.ok(), good.error());
    CHECK((*good)[1].flat == "mud");
    CHECK((*good)[0].slopeEnd == 0.25f);
    CHECK_FALSE(parse(beach).ok());
    CHECK_FALSE(parse(beach + salt + "[moon]\nflat = dust\n").ok());
    CHECK_FALSE(parse(beach + "[salt flat]\nflat = mud\nsteep = rock\nslope = 0.3 0.2\n").ok());
    CHECK_FALSE(parse(beach + salt + "tint = 1\n").ok());
    CHECK_FALSE((*good)[0].flatColor.has_value());
    auto coloured = parse(beach + salt + "color = 0.5 0.25 1\n"); // belongs to the last section
    REQUIRE_MESSAGE(coloured.ok(), coloured.error());
    CHECK((*coloured)[1].flatColor == vec3(0.5f, 0.25f, 1.0f));
    CHECK_FALSE(parse(beach + salt + "color = 0.5 0.25\n").ok());
    CHECK_FALSE(parse(beach + salt + "steep_color = 2 0 0\n").ok());
}
