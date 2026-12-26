#include "world_benchmark.h"

#include "core/profiler.h"
#include "noise/simplex.h"
#include "planet/earthlike.h"
#include "terrain/lod.h"
#include "terrain/patch_mesher.h"

#include <algorithm>
#include <format>
#include <unordered_map>
#include <vector>

namespace exo::bench {
namespace {

// Pretends that every patch is loaded, to see what a viewpoint settles on. One height per patch is enough to count.
class Everything final : public terrain::ResidentPatches {
public:
    explicit Everything(const PlanetSurface& surface) : m_surface(surface) {}
    std::optional<Elevations> find(const PatchId& id) const override {
        const auto [it, isNew] = m_known.try_emplace(id.key());
        if (isNew) {
            const auto e = static_cast<f32>(m_surface.elevation(patchDirection(id, 1, 1, 2), 100.0));
            it->second = {e, e};
        }
        return it->second;
    }

private:
    const PlanetSurface& m_surface;
    mutable std::unordered_map<u64, Elevations> m_known;
};

template <typename F> f64 microsecondsEach(u32 count, F&& f) {
    const auto start = Clock::now();
    for (u32 i = 0; i < count; ++i) f(i);
    return millisecondsSince(start) * 1000.0 / count;
}

dvec3 randomDirection(Random& random) {
    return glm::normalize(dvec3(random.range(-1, 1), random.range(-1, 1), random.range(-1, 1)));
}

} // namespace

std::string measureWorld() {
    constexpr u32 kCells = 64;
    constexpr f64 kPixelsPerRadian = 1715.0; // 1,600 pixels high, 50 degrees of view: the target laptop
    const planet::EarthlikeSurface surface({.seed = Seed{2026}, .radius = 1.5e6});
    const PlanetDesc& planet = surface.desc();
    Random random(Seed{5});
    std::vector<dvec3> directions(4096);
    for (dvec3& d : directions) d = randomDirection(random);

    volatile f64 sink = 0.0; // keeps the work from being optimised away
    std::string out;
    f64 us = microsecondsEach(
        2'000'000, [&](u32 i) { sink = sink + noise::simplex3(directions[i & 4095] * (1.0 + i), Seed{1}).value; });
    out += std::format("simplex noise: {:.3f} us\n", us);
    for (const f64 detail : {0.0, 100.0, 10000.0}) {
        us = microsecondsEach(20'000,
                              [&](u32 i) { sink = sink + surface.sample(directions[i & 4095], detail).elevation; });
        out += std::format("surface sample, detail down to {:.0f} m: {:.2f} us\n", detail, us);
    }

    const terrain::LodSettings lod;
    const terrain::MeshSettings mesh{kCells};
    const std::vector<f64> errors = terrain::estimateLevelErrors(surface, mesh, lod.maxLevel);
    const terrain::PatchMesher mesher(surface, mesh, errors);
    f64 patchMs = 0.0;
    for (const u32 level : {4u, 10u, 16u}) {
        const f64 ms = 1e-3 * microsecondsEach(24, [&](u32 i) {
                           const FacePoint p = directionToFace(directions[i]);
                           const f64 last = static_cast<f64>((1u << level) - 1);
                           const PatchId id{p.face, static_cast<u8>(level), static_cast<u32>(p.s * last),
                                            static_cast<u32>(p.t * last)};
                           sink = sink + mesher.build(id, 1, {})->boundingRadius;
                       });
        patchMs = std::max(patchMs, ms);
        out += std::format("build a patch of {} x {} cells, level {}: {:.2f} ms\n", kCells, kCells, level, ms);
    }

    // In the game a patch is usually built soon after its parent, whose samples the mesher then reuses.
    f64 childMs = 0.0;
    for (u32 i = 0; i < 6; ++i) {
        const FacePoint p = directionToFace(directions[100 + i]);
        const PatchId parent{p.face, 14, static_cast<u32>(p.s * 16383.0), static_cast<u32>(p.t * 16383.0)};
        sink = sink + mesher.build(parent, 1, {})->boundingRadius;
        childMs += 1e-3 * microsecondsEach(4, [&](u32 c) {
                       const PatchId child{p.face, 15, 2 * parent.x + (c & 1), 2 * parent.y + (c >> 1)};
                       sink = sink + mesher.build(child, 1, {})->boundingRadius;
                   });
    }
    out += std::format("the same after its parent, level 15: {:.2f} ms\n", childMs / 6);

    // Over the sea, the ground is kilometres below the camera and little detail is wanted.
    dvec3 place = directions[0];
    while (surface.elevation(place, 0.0) < 200.0) place = randomDirection(random);
    const f64 ground = surface.elevation(place, 0.0);
    const f64 patchMiB =
        static_cast<f64>(sizeof(TerrainPatch) + terrain::patchVertexCount(kCells) * sizeof(TerrainVertex)) / 1048576.0;
    const Everything everything(surface);
    out += std::format("{:>12} {:>7} {:>14} {:>7} {:>12} {:>8} {:>15} {:>12}\n", "height", "drawn", "above horizon",
                       "wanted", "M triangles", "MiB", "worker-seconds", "select, ms");
    for (const f64 height : {4.5e6, 400e3, 50e3, 5e3, 500.0, 2.0}) {
        terrain::LodSelector selector(planet, errors, lod);
        const terrain::LodView view{place * (planet.radius + ground + height), kPixelsPerRadian};
        for (int i = 0; i < 60; ++i) selector.update(view, everything, 1.0);
        const terrain::LodFrame* f = nullptr;
        const f64 selectMs = 1e-3 * microsecondsEach(20, [&](u32) { f = &selector.update(view, everything, 1.0); });
        const auto visible =
            std::count_if(f->drawn.begin(), f->drawn.end(), [](const auto& d) { return d.aboveHorizon; });
        const auto wanted = static_cast<f64>(f->requests.size());
        out += std::format("{:>10.0f} m {:>7} {:>14} {:>7} {:>12.2f} {:>8.0f} {:>15.1f} {:>12.2f}\n", height,
                           f->drawn.size(), visible, f->requests.size(),
                           static_cast<f64>(visible) * 2 * kCells * kCells * 1e-6, wanted * patchMiB,
                           wanted * patchMs * 1e-3, selectMs);
    }
    return out;
}

} // namespace exo::bench
