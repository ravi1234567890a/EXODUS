#include "gameplay/deposits.h"

#include "world/patch.h"

#include <algorithm>
#include <set>

namespace exo::gameplay {
namespace {
constexpr f64 kSampleWavelength = 4.0; // metres; fixed, never taken from a graphics setting
} // namespace

std::vector<Deposit> depositsNear(const PlanetSurface& surface, const Content& content, const dvec3& centre,
                                  f64 radius, const std::string& world) {
    const PlanetDesc& planet = surface.desc();
    const f64 cell = content.tuning.depositCell;
    u8 level = 0;
    while (level < PatchId::kMaxLevel && planet.radius * 1.5707963267948966 / static_cast<f64>(1u << level) > cell)
        ++level;
    const u32 side = 1u << level;

    // Find the cells by walking a grid over the tangent plane, fine enough to touch every cell: the cube-sphere
    // shrinks cells towards the corners of a face, to no less than about half the size.
    const dvec3 up = glm::normalize(centre);
    const TangentFrame frame = tangentFrame(up);
    const f64 step = cell * 0.25;
    const i64 n = static_cast<i64>((radius + cell) / step) + 1;
    std::set<u64> cells;
    for (i64 j = -n; j <= n; ++j)
        for (i64 i = -n; i <= n; ++i) {
            const dvec3 d = glm::normalize(
                up + (frame.east * (static_cast<f64>(i) * step) + frame.north * (static_cast<f64>(j) * step)) /
                         planet.radius);
            const FacePoint p = directionToFace(d);
            const u32 x = std::min(static_cast<u32>(p.s * side), side - 1);
            const u32 y = std::min(static_cast<u32>(p.t * side), side - 1);
            cells.insert(PatchId{p.face, level, x, y}.key());
        }

    std::vector<Deposit> out;
    const Seed seed = planet.seed.child("deposit");
    for (const u64 key : cells) {
        const PatchId id = PatchId::fromKey(key);
        for (const auto& [name, s] : content.scannables) {
            if (s.density <= 0.0 || s.world != world) continue;
            // One stream per cell and mineral, so that adding a mineral never moves another.
            const Seed here = seed.child(name.c_str(), key);
            Random random(here);
            if (random.next01() >= s.density) continue;
            const f64 u = random.next01(), v = random.next01();
            const dvec3 d = faceToDirection({id.face, (id.x + u) / side, (id.y + v) / side});
            const dvec3 offset = d - up;
            if (glm::dot(offset, offset) * planet.radius * planet.radius > radius * radius) continue;
            const SurfaceSample sample = surface.sample(d, kSampleWavelength);
            if (std::find(s.biomes.begin(), s.biomes.end(), sample.biomes[0]) == s.biomes.end()) continue;
            const f64 maxSlope = content.tuning.depositMaxSlope;
            if (glm::dot(sample.slope, sample.slope) > maxSlope * maxSlope) continue;
            if (planet.hasOcean && sample.elevation <= planet.seaLevel) continue;
            out.push_back({here.value | 1, name, d, sample.elevation});
        }
    }
    std::sort(out.begin(), out.end(), [](const Deposit& a, const Deposit& b) { return a.id < b.id; });
    return out;
}

} // namespace exo::gameplay
