#include "ecosystem/population.h"

#include <cmath>

// Only + - * / sqrt here (core/random.h).

namespace exo::ecosystem {
namespace {

// Square metres of a cell, from its two diagonals.
f64 cellArea(const PatchId& cell, f64 radius) {
    const f64 side = 1.0 / static_cast<f64>(u32{1} << cell.level);
    const f64 s = cell.x * side, t = cell.y * side;
    const dvec3 a = faceToDirection({cell.face, s + side, t + side}) - faceToDirection({cell.face, s, t});
    const dvec3 b = faceToDirection({cell.face, s, t + side}) - faceToDirection({cell.face, s + side, t});
    return 0.5 * glm::length(glm::cross(a, b)) * radius * radius;
}

bool livable(const Species& species, const SurfaceSample& s, f64 seaLevel, f64 chance) {
    if (s.elevation - seaLevel < 1.0 || glm::dot(s.slope, s.slope) > species.maxSlope * species.maxSlope) return false;
    f64 share = 0.0;
    for (int i = 0; i < 4; ++i)
        if (s.biomes[i] < planet::kBiomeCount) share += f64{s.weights[i]} * species.biomes[s.biomes[i]];
    return chance < share;
}

} // namespace

u64 animalId(u64 groupId, u32 index) { return Seed{groupId}.child("animal", index).value; }

std::vector<Group> populate(const PlanetSurface& surface, const Bestiary& bestiary, const PatchId& cell) {
    const PlanetDesc& planet = surface.desc();
    const f64 side = 1.0 / static_cast<f64>(u32{1} << cell.level);
    const f64 area = cellArea(cell, planet.radius);
    std::vector<Group> out;
    for (size_t k = 0; k < bestiary.species.size(); ++k) {
        const Species& species = bestiary.species[k];
        const Seed seed = planet.seed.child("creatures").child(species.name.c_str()).child("cell", cell.key());
        const f64 expected = species.density * 1e-6 * area;
        const f64 whole = std::floor(expected);
        const u32 count =
            static_cast<u32>(whole) + (Random(seed.child("count")).next01() < expected - whole ? 1u : 0u);
        for (u32 i = 0; i < count; ++i) {
            const Seed own = seed.child("group", i);
            Random random(own);
            const f64 s = (cell.x + random.next01()) * side;
            const f64 t = (cell.y + random.next01()) * side;
            const f64 chance = random.next01();
            const u32 size = species.groupMin + random.below(species.groupMax - species.groupMin + 1);
            const dvec3 home = faceToDirection({cell.face, s, t});
            if (!livable(species, surface.sample(home, 1.0), planet.seaLevel, chance)) continue;
            out.push_back({own.child("id").value, static_cast<u16>(k), home, size});
        }
    }
    return out;
}

} // namespace exo::ecosystem
