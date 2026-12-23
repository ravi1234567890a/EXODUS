#pragma once
// Who lives where. Like all world generation, the result depends only on the planet, the data file and the cell, so
// the same herd is in the same valley on every visit and every machine.
#include "ecosystem/species.h"
#include "world/patch.h"
#include "world/planet.h"

#include <vector>

namespace exo::ecosystem {

struct Group {
    u64 id = 0;
    u16 species = 0;  // index into Bestiary::species
    dvec3 home{0.0};  // unit direction, planet surface frame
    u32 size = 0;     // animals
};

// The groups that live in one cell of the bestiary's level.
[[nodiscard]] std::vector<Group> populate(const PlanetSurface& surface, const Bestiary& bestiary, const PatchId& cell);

// The id of one animal of a group.
[[nodiscard]] u64 animalId(u64 groupId, u32 index);

} // namespace exo::ecosystem
