#include "planet/earthlike.h"
#include "terrain/lod.h"
#include "terrain/water.h"
#include "terrain_test_surface.h"

#include <doctest.h>

#include <bit>
#include <chrono>
#include <map>
#include <set>
#include <unordered_map>

using namespace exo;
using namespace exo::terrain;

namespace {

constexpr u32 kCells = 8;
constexpr f64 kPixels = 1385.0; // 1600 pixels high, 60 degree field of view
constexpr f64 kGravity = 9.81;

// WavePlanet with a sea at elevation 0, which floods about half of it.
class SeaPlanet final : public PlanetSurface {
public:
    explicit SeaPlanet(bool ocean = true) {
        m_desc = m_land.desc();
        m_desc.hasOcean = ocean;
    }
    const PlanetDesc& desc() const override { return m_desc; }
    f64 elevation(const dvec3& d, f64 minWavelength) const override { return m_land.elevation(d, minWavelength); }
    SurfaceSample sample(const dvec3& d, f64 minWavelength) const override {
        SurfaceSample s = m_land.sample(d, minWavelength);
        if (m_desc.hasOcean) s.waterElevation = m_desc.seaLevel;
        return s;
    }

private:
    test::WavePlanet m_land{1.5e6, 1.0e6, 50.0};
    PlanetDesc m_desc;
};

const SeaPlanet& testPlanet() {
    static const SeaPlanet p;
    return p;
}

// A direction with water of about `depth` metres, found by walking down from a random start.
dvec3 seaOfDepth(f64 depth, u64 seed) {
    Random random(Seed{seed}.child("sea"));
    dvec3 wet{0}, dry{0};
    while (wet == dvec3(0) || dry == dvec3(0)) {
        const dvec3 d = glm::normalize(dvec3(random.range(-1, 1), random.range(-1, 1), random.range(-1, 1)));
        (-testPlanet().elevation(d, 0) > depth ? wet : dry) = d;
    }
    for (int i = 0; i < 60; ++i) {
        const dvec3 middle = glm::normalize(wet + dry);
        (-testPlanet().elevation(middle, 0) > depth ? wet : dry) = middle;
    }
    return wet;
}

vec3 up(const dvec3& direction) { return vec3(direction); }

} // namespace

TEST_CASE("water: waves repeat every period, move with time and die out in the shallows") {
    const auto waves = waterWaves(100.0, kGravity);
    const vec3 at(123.25f, 2000.5f, 4000.75f), radial = up(glm::normalize(dvec3(1, 2, 3)));
    const WaterSurfacePoint here = waterWaveShape(waves, at, radial, 50.0f, 0.0f);
    for (const vec3 shift : {vec3(shader::WATER_PERIOD, 0, 0), vec3(0, -shader::WATER_PERIOD, 0)}) {
        const WaterSurfacePoint there = waterWaveShape(waves, at + shift, radial, 50.0f, 0.0f);
        CHECK(glm::distance(here.offset, there.offset) < 2e-3f);
    }
    CHECK(waterWrap(dvec3(-1.0, 4097.0, 1.5e6)) == vec3(4095.0f, 1.0f, static_cast<f32>(std::fmod(1.5e6, 4096.0))));
    const auto later = waterWaves(101.0, kGravity);
    CHECK(glm::distance(here.offset, waterWaveShape(later, at, radial, 50.0f, 0.0f).offset) > 0.05f);
    CHECK(glm::length(waterWaveShape(waves, at, radial, 0.0f, 0.0f).offset) == 0.0f);
    CHECK(glm::length(waterWaveShape(waves, at, radial, -3.0f, 0.0f).offset) == 0.0f);
    CHECK(glm::length(waterWaveShape(waves, at, radial, 50.0f, 100.0f).offset) == 0.0f); // too coarse for any wave

    // Somewhere on the planet every axis is some wave's vertical; the rest must still make a sea there.
    for (const dvec3& d : {dvec3(1, 0, 0), dvec3(0, 1, 0), dvec3(0, 0, 1), dvec3(0, 1, 1.618), dvec3(1, 1.618, 0)}) {
        f32 highest = 0;
        for (int i = 0; i < 400; ++i)
            highest = std::max(highest, std::abs(glm::dot(waterWaveShape(waves, vec3(static_cast<f32>(i) * 2.3f, 7, 11),
                                                                         up(glm::normalize(d)), 50.0f, 0.0f)
                                                              .offset,
                                                          up(glm::normalize(d)))));
        CHECK(highest > 0.5f);
        CHECK(highest <= waveReach());
    }
}

TEST_CASE("water: the normal is that of the displaced surface") {
    const auto waves = waterWaves(12.0, kGravity);
    const vec3 radial = up(glm::normalize(dvec3(0.3, 1, -0.6)));
    const vec3 e1 = glm::normalize(glm::cross(radial, vec3(1, 0, 0))), e2 = glm::cross(radial, e1);
    Random random(Seed{3}.child("normals"));
    for (int i = 0; i < 100; ++i) {
        const vec3 at(static_cast<f32>(random.range(0, 500)), static_cast<f32>(random.range(0, 500)),
                      static_cast<f32>(random.range(0, 500)));
        const auto surface = [&](const vec3& p) { return p + waterWaveShape(waves, p, radial, 50.0f, 0.0f).offset; };
        constexpr f32 step = 0.05f;
        const vec3 numeric = glm::normalize(glm::cross(surface(at + e1 * step) - surface(at - e1 * step),
                                                       surface(at + e2 * step) - surface(at - e2 * step)));
        CHECK(glm::distance(numeric, waterWaveShape(waves, at, radial, 50.0f, 0.0f).normal) < 0.01f);
    }
}

TEST_CASE("water: patches carry depth, and dry ones carry nothing") {
    const WaterMesher mesher(testPlanet(), {kCells});
    const dvec3 coast = seaOfDepth(0.0, 1);
    const FacePoint f = directionToFace(coast);
    const u8 level = 14;
    const PatchId id{f.face, level, static_cast<u32>(f.s * (1u << level)), static_cast<u32>(f.t * (1u << level))};
    const auto patch = mesher.build(id, 7, {});
    REQUIRE(patch);
    CHECK(patch->version == 7);
    REQUIRE(patch->vertices.size() == patchVertexCount(kCells));
    CHECK(patch->minDepth < 0.0f); // the coast runs through it
    CHECK(patch->maxDepth > 0.0f);
    const f64 wavelength = levelWavelength(testPlanet().desc(), kCells, level);
    for (u32 j = 0; j <= kCells; ++j)
        for (u32 i = 0; i <= kCells; ++i) {
            const WaterVertex& v = patch->vertices[j * (kCells + 1) + i];
            const dvec3 d = patchDirection(id, i, j, kCells);
            REQUIRE(glm::distance(patch->origin + dvec3(v.position), d * testPlanet().desc().radius) < 1e-4);
            REQUIRE(v.depth == static_cast<f32>(-testPlanet().elevation(d, wavelength)));
            REQUIRE(v.level == 0.0f);
            REQUIRE(v.waveDepth == v.depth); // the sea
            if (i % 2 == 0 && j % 2 == 0) {
                REQUIRE(v.parentStep == vec3(0));
                REQUIRE(v.parentWaveDepths[0] == static_cast<f32>(-testPlanet().elevation(d, 2.0 * wavelength)));
            }
        }

    // Far inland there is nothing to draw, but the patch still exists, so the selector does not ask again.
    Random random(Seed{5}.child("land"));
    dvec3 land{0};
    while (testPlanet().elevation(land, 0) < 200.0 || land == dvec3(0))
        land = glm::normalize(dvec3(random.range(-1, 1), random.range(-1, 1), random.range(-1, 1)));
    const FacePoint g = directionToFace(land);
    const auto dry = mesher.build(
        {g.face, level, static_cast<u32>(g.s * (1u << level)), static_cast<u32>(g.t * (1u << level))}, 0, {});
    REQUIRE(dry);
    CHECK(dry->vertices.empty());

    const SeaPlanet airless(false);
    CHECK(WaterMesher(airless, {kCells}).build(id, 0, {})->vertices.empty());
    CHECK_FALSE(waterAt(airless, seaOfDepth(100.0, 2), 0.0));
    CHECK_FALSE(waterAt(testPlanet(), land, 0.0));
    CancelToken cancel;
    cancel.cancel();
    CHECK(mesher.build(id, 0, cancel) == nullptr);
}

TEST_CASE("water: the height query is the surface the finest patches draw") {
    const u32 maxLevel = waterMaxLevel(testPlanet().desc(), kCells);
    CHECK(vertexSpacing(testPlanet().desc(), kCells, maxLevel) <= 4.5 / 4);
    const WaterMesher mesher(testPlanet(), {kCells});
    f64 worst = 0, highest = 0;
    for (u64 k = 0; k < 40; ++k) {
        const dvec3 sea = seaOfDepth(20.0 + static_cast<f64>(k), 10 + k);
        const FacePoint f = directionToFace(sea);
        const u32 n = 1u << maxLevel;
        const PatchId id{f.face, static_cast<u8>(maxLevel), static_cast<u32>(f.s * n), static_cast<u32>(f.t * n)};
        const auto patch = mesher.build(id, 0, {});
        REQUIRE_FALSE(patch->vertices.empty());
        const f64 time = 37.5 * static_cast<f64>(k);
        const auto waves = waterWaves(time, testPlanet().desc().surfaceGravity);
        for (const u32 at : {10u, 31u, 58u}) {
            const WaterSurfacePoint drawn =
                waterVertexShape(waves, waterWrap(patch->origin), vec3(patch->origin), patch->vertices[at], 0.0f, 0.0f);
            const dvec3 point = patch->origin + dvec3(drawn.offset);
            const auto found = waterAt(testPlanet(), glm::normalize(point), time);
            REQUIRE(found);
            worst = std::max(worst, std::abs(found->height - (glm::length(point) - testPlanet().desc().radius)));
            highest = std::max(highest, std::abs(found->height));
            CHECK(glm::distance(found->normal, dvec3(drawn.normal)) < 0.02);
            CHECK(found->depth > 0);
        }
    }
    MESSAGE("height query against drawn vertices: ", worst, " m");
    CHECK(worst < 0.005);
    CHECK(highest > 0.3);
}

namespace {

class Store final : public ResidentPatches {
public:
    std::optional<Elevations> find(const PatchId& id) const override {
        if (!m_patches.contains(id.key())) return {};
        return Elevations{get(id).minSurface, get(id).maxSurface};
    }
    const WaterPatch& get(const PatchId& id) const { return *m_patches.at(id.key()); }
    void serve(const LodFrame& f) {
        for (const PatchRequest& r : f.requests)
            if (!m_patches.contains(r.id.key())) m_patches[r.id.key()] = m_mesher.build(r.id, 0, {});
    }

private:
    WaterMesher m_mesher{testPlanet(), {kCells}};
    std::map<u64, std::unique_ptr<WaterPatch>> m_patches;
};

struct DirectionHash {
    size_t operator()(const dvec3& d) const {
        return mix64(std::bit_cast<u64>(d.x) ^ mix64(std::bit_cast<u64>(d.y) ^ mix64(std::bit_cast<u64>(d.z))));
    }
};

} // namespace

TEST_CASE("water: the selected patches meet without cracks, waves included") {
    const PlanetDesc sea = waterPlanet(testPlanet().desc());
    const u32 maxLevel = waterMaxLevel(sea, kCells);
    const auto errors = waterLevelErrors(sea, kCells, maxLevel);
    for (u32 l = 1; l <= maxLevel; ++l) CHECK(errors[l] <= errors[l - 1]);
    const auto waves = waterWaves(5.0, sea.surfaceGravity);

    // Over deep water, at a coast and at a cube corner; from a swimmer's eye to orbit.
    for (const dvec3& direction : {seaOfDepth(500.0, 3), seaOfDepth(0.5, 4), glm::normalize(dvec3(1, 1, 1))})
        for (const f64 height : {2.0, 300.0, 3.0e5}) {
            CAPTURE(height);
            LodSelector lod(sea, errors, {.pixelError = 4, .maxLevel = maxLevel});
            Store store;
            const LodView view{direction * (sea.radius + height), kPixels};
            for (int i = 0; i < 60; ++i) store.serve(lod.update(view, store, 1.0));
            const LodFrame& f = lod.update(view, store, 1.0);

            u32 finest = 0, wet = 0;
            std::unordered_map<dvec3, dvec3, DirectionHash> seen;
            f64 worst = 0;
            for (const DrawnPatch& d : f.drawn) {
                finest = std::max<u32>(finest, d.id.level);
                const WaterPatch& p = store.get(d.id);
                if (p.vertices.empty()) continue;
                ++wet;
                const auto place = [&](u32 i, u32 j) {
                    const WaterVertex& v = p.vertices[j * (kCells + 1) + i];
                    const f32 distance = static_cast<f32>(glm::distance(p.origin + dvec3(v.position), view.position));
                    const f32 morph = morphFactor(f.morph, d, i, j, kCells, distance, v.level);
                    return p.origin + dvec3(waterVertexShape(waves, waterWrap(p.origin), vec3(p.origin), v,
                                                             static_cast<f32>(p.spacing), morph)
                                                .offset);
                };
                const f64 size = 1.5e6 * maxPatchDiameter(d.id.level);
                for (u32 k = 0; k < gridVertexCount(kCells); ++k) {
                    const uvec2 g = gridPoint(k, kCells);
                    const bool sSide = g.x == 0 || g.x == kCells, tSide = g.y == 0 || g.y == kCells;
                    if (!sSide && !tSide) continue;
                    const dvec3 at = place(g.x, g.y);
                    const u32 along = sSide ? g.y : g.x;
                    const size_t edge = sSide ? (g.x ? 1 : 0) : (g.y ? 3 : 2);
                    // Against a coarser patch every second vertex lies on the line between its neighbours.
                    if (along % 2 == 1 && d.edges[edge].lo == 1 && d.edges[edge].hi == 1) {
                        const u32 ds = sSide ? 0 : 1, dt = sSide ? 1 : 0;
                        const dvec3 middle = 0.5 * (place(g.x - ds, g.y - dt) + place(g.x + ds, g.y + dt));
                        worst = std::max(worst, glm::distance(middle, at) / (1e-3 + 3e-7 * size));
                    }
                    const auto [it, isNew] = seen.try_emplace(patchDirection(d.id, g.x, g.y, kCells), at);
                    if (!isNew) worst = std::max(worst, glm::distance(it->second, at) / (1e-3 + 3e-7 * size));
                }
            }
            MESSAGE("camera ", height, " m: ", f.drawn.size(), " patches, ", wet, " wet, finest level ", finest,
                    ", worst gap ", worst, " of the allowance");
            CHECK(worst < 1.0);
            CHECK(wet > 0);
            if (height <= 2.0) CHECK(finest == maxLevel); // full waves next to a swimmer, however deep the sea
            CHECK(f.drawn.size() < 6000);
        }
}

TEST_CASE("water benchmark on the Earth-like planet (run with --no-skip)" * doctest::skip()) {
    using Clock = std::chrono::steady_clock;
    const planet::EarthlikeSurface earth({.seed = Seed{42}.child("planet")});
    constexpr u32 cells = 32;
    const PlanetDesc sea = waterPlanet(earth.desc());
    const u32 maxLevel = waterMaxLevel(sea, cells);
    const WaterMesher mesher(earth, {cells});

    // Off a coast: walk from a land point towards a sea point until the water is 5 m deep.
    Random random(Seed{8}.child("coast"));
    dvec3 wet{0}, dry{0};
    while (wet == dvec3(0) || dry == dvec3(0)) {
        const dvec3 d = glm::normalize(dvec3(random.range(-1, 1), random.range(-1, 1), random.range(-1, 1)));
        (earth.elevation(d, 0) < -5 ? wet : dry) = d;
    }
    for (int i = 0; i < 60; ++i) {
        const dvec3 middle = glm::normalize(wet + dry);
        (earth.elevation(middle, 0) < -5 ? wet : dry) = middle;
    }

    struct Built final : ResidentPatches {
        struct Seen {
            bool wet;
            std::pair<f32, f32> surface;
        };
        std::map<u64, Seen> patches;
        std::optional<Elevations> find(const PatchId& id) const override {
            if (!patches.contains(id.key())) return {};
            const auto [low, high] = patches.at(id.key()).surface;
            return Elevations{low, high};
        }
    };
    for (const f64 height : {2.0, 1000.0, 3.0e5}) {
        LodSelector lod(sea, waterLevelErrors(sea, cells, maxLevel), {.maxLevel = maxLevel});
        Built built;
        const LodView view{wet * (sea.radius + height), kPixels};
        f64 ms = 0;
        for (int i = 0; i < 60; ++i)
            for (const PatchRequest& r : lod.update(view, built, 1.0).requests) {
                if (built.patches.contains(r.id.key())) continue;
                const auto start = Clock::now();
                const auto patch = mesher.build(r.id, 0, {});
                ms += std::chrono::duration<f64, std::milli>(Clock::now() - start).count();
                built.patches[r.id.key()] = {!patch->vertices.empty(), {patch->minSurface, patch->maxSurface}};
            }
        const LodFrame& f = lod.update(view, built, 1.0);
        size_t drawn = 0, visible = 0;
        for (const DrawnPatch& d : f.drawn)
            if (built.patches.at(d.id.key()).wet) ++drawn, visible += d.aboveHorizon;
        MESSAGE("camera ", height, " m: ", built.patches.size(), " patches built, ", ms / built.patches.size(),
                " ms each; ", drawn, " wet drawn, ", visible, " above the horizon, ",
                static_cast<f64>(visible * 2 * cells * cells) / 1e6, " M triangles");
    }
}

TEST_CASE("water: rivers and lakes of the Earth-like planet stand above the sea, calm, and have no cracks") {
    const planet::EarthlikeSurface earth({.seed = Seed{42}.child("planet")});
    const PlanetDesc& desc = earth.desc();

    // Water well above sea level, found by trying random places.
    Random random(Seed{4}.child("inland"));
    dvec3 river{0};
    f64 level = 0, depth = 0;
    for (int tries = 0; tries < 2'000'000 && river == dvec3(0); ++tries) {
        const dvec3 d = glm::normalize(dvec3(random.range(-1, 1), random.range(-1, 1), random.range(-1, 1)));
        const SurfaceSample s = earth.sample(d, 0.0);
        if (s.waterElevation > 50.0 && s.waterElevation - s.elevation > 1.0)
            river = d, level = s.waterElevation, depth = s.waterElevation - s.elevation;
    }
    REQUIRE(river != dvec3(0));

    const auto found = waterAt(earth, river, 10.0);
    REQUIRE(found);
    CHECK(found->depth == doctest::Approx(depth));
    CHECK(std::abs(found->height - level) < 0.15); // ripples, no swell
    CHECK(waveDepth(desc, level, depth) <= 0.35);
    CHECK(waveDepth(desc, desc.seaLevel, 40.0) == 40.0);

    const PlanetDesc waters = waterPlanet(desc);
    CHECK(waters.maxElevation >= desc.maxElevation);
    const u32 maxLevel = waterMaxLevel(waters, kCells);
    const auto waves = waterWaves(10.0, desc.surfaceGravity);

    struct Built final : ResidentPatches {
        std::map<u64, std::unique_ptr<WaterPatch>> patches;
        std::optional<Elevations> find(const PatchId& id) const override {
            const auto it = patches.find(id.key());
            if (it == patches.end()) return {};
            return Elevations{it->second->minSurface, it->second->maxSurface};
        }
    } built;
    const WaterMesher mesher(earth, {kCells});
    LodSelector lod(waters, waterLevelErrors(waters, kCells, maxLevel), {.pixelError = 4, .maxLevel = maxLevel});
    const LodView view{river * (desc.radius + level + 2.0), kPixels};
    for (int i = 0; i < 60; ++i)
        for (const PatchRequest& r : lod.update(view, built, 1.0).requests)
            if (!built.patches.contains(r.id.key())) built.patches[r.id.key()] = mesher.build(r.id, 0, {});
    const LodFrame& f = lod.update(view, built, 1.0);

    u32 finest = 0;
    std::unordered_map<dvec3, dvec3, DirectionHash> seen;
    f64 worst = 0;
    for (const DrawnPatch& d : f.drawn) {
        const WaterPatch& p = *built.patches.at(d.id.key());
        if (p.vertices.empty()) continue;
        finest = std::max<u32>(finest, d.id.level);
        const auto place = [&](u32 i, u32 j) {
            const WaterVertex& v = p.vertices[j * (kCells + 1) + i];
            const f32 distance = static_cast<f32>(glm::distance(p.origin + dvec3(v.position), view.position));
            const f32 morph = morphFactor(f.morph, d, i, j, kCells, distance, v.level);
            return p.origin + dvec3(waterVertexShape(waves, waterWrap(p.origin), vec3(p.origin), v,
                                                     static_cast<f32>(p.spacing), morph)
                                        .offset);
        };
        const f64 size = 1.5e6 * maxPatchDiameter(d.id.level);
        for (u32 k = 0; k < gridVertexCount(kCells); ++k) {
            const uvec2 g = gridPoint(k, kCells);
            const bool sSide = g.x == 0 || g.x == kCells, tSide = g.y == 0 || g.y == kCells;
            if (!sSide && !tSide) continue;
            const dvec3 at = place(g.x, g.y);
            const u32 along = sSide ? g.y : g.x;
            const size_t edge = sSide ? (g.x ? 1 : 0) : (g.y ? 3 : 2);
            if (along % 2 == 1 && d.edges[edge].lo == 1 && d.edges[edge].hi == 1) {
                const u32 ds = sSide ? 0 : 1, dt = sSide ? 1 : 0;
                const dvec3 middle = 0.5 * (place(g.x - ds, g.y - dt) + place(g.x + ds, g.y + dt));
                worst = std::max(worst, glm::distance(middle, at) / (1e-3 + 3e-7 * size));
            }
            const auto [it, isNew] = seen.try_emplace(patchDirection(d.id, g.x, g.y, kCells), at);
            if (!isNew) worst = std::max(worst, glm::distance(it->second, at) / (1e-3 + 3e-7 * size));
        }
    }
    MESSAGE("water at ", level, " m: ", f.drawn.size(), " patches, finest level ", finest, ", worst gap ", worst,
            " of the allowance");
    CHECK(finest == maxLevel); // full detail next to a river high above the sea
    CHECK(worst < 1.0);
}
