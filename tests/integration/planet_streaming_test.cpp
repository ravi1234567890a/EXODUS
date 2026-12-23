// Checkpoint A: the real planet, the patch mesher, the level-of-detail selector and the scheduler working together, on
// real worker threads, while a camera flies from orbit to the ground.
#include "core/profiler.h"
#include "planet/earthlike.h"
#include "streaming/scheduler.h"
#include "streaming/terrain_layer.h"
#include "terrain/lod.h"
#include "terrain/patch_mesher.h"

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <thread>

using namespace exo;
using terrain::LodFrame;

namespace {

// Sanitizer builds are many times slower. They do the same things with less of them: their job is to catch bad memory
// use, and the ordinary builds judge the planet at full size.
#ifdef EXO_TEST_SANITIZED
constexpr f64 kStillPixelError = 32.0;
constexpr u32 kErrorSamples = 2000;
constexpr u32 kCells = 8;
constexpr u32 kMaxLevel = 14;
#else
constexpr f64 kStillPixelError = 8.0; // coarser than the game, to settle within seconds
constexpr u32 kErrorSamples = 20000;
constexpr u32 kCells = 16; // a quarter of the game's, so that a whole flight takes seconds
constexpr u32 kMaxLevel = terrain::LodSettings{}.maxLevel;
#endif
constexpr f64 kPixelsPerRadian = 1000.0;

struct World {
    explicit World(f64 pixelError = terrain::LodSettings{}.pixelError) { lodSettings.pixelError = pixelError; }
    planet::EarthlikeSurface surface{{.seed = Seed{2026}, .radius = 1.5e6}};
    terrain::MeshSettings mesh{kCells};
    terrain::LodSettings lodSettings{.maxLevel = kMaxLevel};
    std::vector<f64> errors = terrain::estimateLevelErrors(surface, mesh, lodSettings.maxLevel);
    std::shared_ptr<const TerrainPatchBuilder> mesher = std::make_shared<terrain::PatchMesher>(surface, mesh, errors);
    dvec3 landing = findLand();

private:
    // Over the sea, the ground is kilometres below the camera and little detail is wanted.
    [[nodiscard]] dvec3 findLand() const {
        Random random(Seed{3});
        for (;;) {
            const dvec3 d = glm::normalize(dvec3(random.range(-1, 1), random.range(-1, 1), random.range(-1, 1)));
            if (const f64 e = surface.elevation(d, 0.0); e > 200.0 && e < 1500.0) return d;
        }
    }
};

// What the game will do each frame. The one place where all four modules meet.
class Streamer final : public terrain::ResidentPatches {
public:
    Streamer(const World& world, streaming::Executor& executor, const streaming::SchedulerConfig& config)
        : m_scheduler(executor, config), m_layer(m_scheduler.addLayer(streaming::terrainLayer(world.mesher))),
          m_lod(world.surface.desc(), world.errors, world.lodSettings) {}

    const LodFrame& frame(const dvec3& camera, f64 dt) {
        const LodFrame& f = m_lod.update({camera, kPixelsPerRadian}, *this, dt);
        std::vector<streaming::Request> requests;
        for (const terrain::PatchRequest& r : f.requests)
            requests.push_back({r.id.key(), 1, r.priority, kPatchBytes, r.group, r.inUse});
        m_scheduler.setWanted(m_layer, std::span<const streaming::Request>(requests));
        m_scheduler.update();
        return f;
    }
    [[nodiscard]] std::shared_ptr<const TerrainPatch> patch(const PatchId& id) const {
        return m_scheduler.find(m_layer, id.key()).content;
    }
    [[nodiscard]] std::optional<Elevations> find(const PatchId& id) const override {
        const auto p = patch(id);
        if (!p) return std::nullopt;
        return Elevations{p->minElevation, p->maxElevation};
    }
    [[nodiscard]] const streaming::Scheduler& scheduler() const { return m_scheduler; }

    static constexpr size_t kPatchBytes =
        sizeof(TerrainPatch) + terrain::patchVertexCount(kCells) * sizeof(TerrainVertex);

private:
    streaming::Scheduler m_scheduler;
    streaming::Layer<TerrainPatch> m_layer;
    terrain::LodSelector m_lod;
};

struct Vec3Less {
    bool operator()(const dvec3& a, const dvec3& b) const {
        return a.x != b.x ? a.x < b.x : a.y != b.y ? a.y < b.y : a.z < b.z;
    }
};

struct Gaps {
    f64 worst = 0.0; // metres, relative to the depth of the finer patch's skirt; above 1 a crack is visible
    size_t shared = 0;
};

// Places every edge vertex as the vertex shader will, and compares the patches that share it.
Gaps measureGaps(const LodFrame& f, const Streamer& streamer, const World& world, const dvec3& camera) {
    std::map<dvec3, std::pair<dvec3, u8>, Vec3Less> seen; // direction: position, level
    Gaps gaps;
    const auto compare = [&](const dvec3& a, const dvec3& b, u8 level) {
        const f64 skirt = 0.02 * terrain::vertexSpacing(world.surface.desc(), kCells, level);
        gaps.worst = std::max(gaps.worst, glm::distance(a, b) / skirt);
        ++gaps.shared;
    };
    for (const terrain::DrawnPatch& d : f.drawn) {
        const auto patch = streamer.patch(d.id);
        if (!patch) continue;
        const auto placed = [&](u32 i, u32 j) {
            const TerrainVertex& v = patch->vertices[j * (kCells + 1) + i];
            const f32 distance = glm::length(vec3(patch->origin - camera) + v.position);
            const f32 morph = terrain::morphFactor(f.morph, d, i, j, kCells, distance, v.elevation);
            return patch->origin + dvec3(v.position + v.morphOffset * morph);
        };
        for (u32 edge = 0; edge < 4; ++edge) {
            const auto point = [&](u32 k) {
                const uvec2 p = terrain::gridPoint(terrain::gridVertexCount(kCells) + edge * (kCells + 1) + k, kCells);
                return p;
            };
            const PatchId beside = terrain::neighbour(d.id, static_cast<terrain::Edge>(edge));
            const bool sameLevel =
                std::any_of(f.drawn.begin(), f.drawn.end(), [&](const auto& o) { return o.id == beside; });
            const bool coarser =
                !sameLevel && d.id.level > 0 &&
                std::any_of(f.drawn.begin(), f.drawn.end(), [&](const auto& o) { return o.id == beside.parent(); });
            for (u32 k = 0; k <= kCells; ++k) {
                const uvec2 p = point(k);
                const dvec3 at = placed(p.x, p.y);
                if (coarser && k % 2 == 1) { // lies in the middle of the coarser patch's edge
                    const uvec2 a = point(k - 1), b = point(k + 1);
                    compare(at, 0.5 * (placed(a.x, a.y) + placed(b.x, b.y)), d.id.level);
                    continue;
                }
                const auto [other, isNew] =
                    seen.try_emplace(patchDirection(d.id, p.x, p.y, kCells), std::pair{at, d.id.level});
                if (!isNew) compare(at, other->second.first, std::max(d.id.level, other->second.second));
            }
        }
    }
    return gaps;
}

// Camera height falls from 4,500 km to 2 m above the ground, then it flies along at 300 m/s.
dvec3 cameraAt(const World& world, int frame, int descent) {
    const f64 t = std::min(1.0, static_cast<f64>(frame) / descent);
    const f64 sideways = 5.0 * std::max(0, frame - descent); // metres
    const dvec3 direction =
        glm::normalize(world.landing + dvec3(0.3, 0.1, -0.2) * (1.0 - t) + dvec3(0.8, 0.0, -0.5) * (sideways / 1.5e6));
    const f64 ground = std::max(world.surface.elevation(direction, 0.0), 0.0);
    return direction * (1.5e6 + ground + 2.0 * std::pow(4.5e6 / 2.0, 1.0 - t));
}

f64 facesCovered(const LodFrame& f) { // 6 when every place is covered exactly once; exact, being sums of powers of 2
    f64 area = 0.0;
    for (const auto& d : f.drawn) area += std::ldexp(1.0, -2 * d.id.level);
    return area;
}

} // namespace

TEST_CASE("planet streaming: from orbit to the ground without holes, cracks or running over the memory budget") {
    const World world;
    JobSystem jobs(3);
    streaming::JobSystemExecutor executor(jobs);
    streaming::SchedulerConfig config;
    config.memoryBudget = size_t{256} << 20;
    Streamer streamer(world, executor, config);

    constexpr int kDescent = 240, kFrames = 360;
    bool started = false;
    f64 worstGap = 0.0;
    u8 deepest = 0;
    for (int i = 0; i < kFrames; ++i) {
        const dvec3 camera = cameraAt(world, i, kDescent);
        const LodFrame& f = streamer.frame(camera, 1.0 / 60.0);
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
        if (f.drawn.empty()) {
            REQUIRE_FALSE(started); // once there is a planet, it never disappears
            continue;
        }
        started = true;
        REQUIRE(facesCovered(f) == 6.0);
        for (const auto& d : f.drawn) {
            REQUIRE(streamer.patch(d.id) != nullptr);
            deepest = std::max(deepest, d.id.level);
        }
        const auto& stats = streamer.scheduler().stats();
        REQUIRE(stats.residentBytes + stats.reservedBytes <= config.memoryBudget);
        if (i % 6 == 0) {
            const Gaps gaps = measureGaps(f, streamer, world, camera);
            CAPTURE(i);
            CHECK(gaps.worst < 1.0);
            worstGap = std::max(worstGap, gaps.worst);
        }
    }
    CHECK(started);
    const auto& stats = streamer.scheduler().stats();
    CHECK(stats.estimateOverruns == 0);
    CHECK(stats.failures == 0);
    MESSAGE("deepest level ", int{deepest}, ", ", stats.started, " patches started, ", stats.cancelled,
            " cancelled, worst gap ", worstGap, " of the skirt's depth");
}

TEST_CASE("planet streaming: a still camera settles, on the same patches with the same bits however jobs are run") {
    const World world(kStillPixelError);
    const dvec3 camera = cameraAt(world, 1000, 1000);
    std::vector<std::shared_ptr<const TerrainPatch>> first;
    for (const u32 workers : {1u, 3u}) {
        JobSystem jobs(workers);
        streaming::JobSystemExecutor executor(jobs);
        Streamer streamer(world, executor, {});
        const LodFrame* f = nullptr;
        int frames = 0;
        size_t drawn = 0;
        f64 mainThreadMs = 0.0;
        const auto began = Clock::now();
        for (int still = 0; still < 60 && millisecondsSince(began) < 240e3; ++frames) {
            const auto start = Clock::now();
            f = &streamer.frame(camera, 1.0 / 60.0);
            mainThreadMs = std::max(mainThreadMs, millisecondsSince(start));
            still = streamer.scheduler().idle() && f->drawn.size() == drawn ? still + 1 : 0;
            drawn = f->drawn.size();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        REQUIRE(millisecondsSince(began) < 240e3);
        std::vector<std::shared_ptr<const TerrainPatch>> patches;
        u8 deepest = 0;
        for (const auto& d : f->drawn) {
            patches.push_back(streamer.patch(d.id));
            deepest = std::max(deepest, d.id.level);
        }
        CHECK(deepest == world.lodSettings.maxLevel);
        CHECK(measureGaps(*f, streamer, world, camera).worst < 1.0);
        if (first.empty()) {
            first = patches;
            MESSAGE(patches.size(), " patches drawn, ", f->requests.size(), " wanted, settled after ", frames,
                    " frames; the slowest took ", mainThreadMs, " ms of the main thread");
            continue;
        }
        REQUIRE(patches.size() == first.size());
        for (size_t i = 0; i < patches.size(); ++i) {
            REQUIRE(patches[i]->id == first[i]->id);
            REQUIRE(std::memcmp(patches[i]->vertices.data(), first[i]->vertices.data(),
                                first[i]->vertices.size() * sizeof(TerrainVertex)) == 0);
        }
    }
}

TEST_CASE("planet streaming: estimated level errors cover 98% of the real planet") {
    // The pixel-error promise rests on these estimates: 99% of places, judged from 2,048 samples. Measure
    // independently.
    const World world;
    const PlanetDesc& planet = world.surface.desc();
    Random random(Seed{77});
    for (u32 level = 0; level <= world.lodSettings.maxLevel; level += 3) {
        f64 worst = 0.0;
        u32 above = 0;
        constexpr u32 kSamples = kErrorSamples;
        const f64 wavelength = terrain::levelWavelength(planet, kCells, level);
        for (u32 k = 0; k < kSamples; ++k) {
            const PatchId id{static_cast<u8>(random.below(6)), static_cast<u8>(level), random.below(1u << level),
                             random.below(1u << level)};
            const u32 i = random.below(kCells), j = random.below(kCells);
            const auto corner = [&](u32 a, u32 b) {
                const dvec3 d = patchDirection(id, i + a, j + b, kCells);
                return d * (planet.radius + world.surface.elevation(d, wavelength));
            };
            // The middle of a random triangle of the mesh, against the true ground below it.
            const dvec3 p = (corner(0, 0) + corner(1, 1) + (k % 2 ? corner(1, 0) : corner(0, 1))) / 3.0;
            const f64 radius = glm::length(p);
            const f64 error = std::abs(radius - planet.radius - world.surface.elevation(p / radius, 0.0));
            worst = std::max(worst, error);
            above += error > world.errors[level];
        }
        MESSAGE("level ", level, ": estimate ", world.errors[level], " m, worst of ", kSamples, " places ", worst,
                " m, ", above, " above the estimate");
        CHECK(above < kSamples / 50);
    }
}
