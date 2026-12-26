#pragma once
// Where minerals lie. Placement follows from the planet seed and the surface alone, so the same deposits are found
// on every machine and at every graphics setting, and a save only needs to list those already taken.
#include "gameplay/content.h"
#include "world/planet.h"

#include <string>
#include <vector>

namespace exo::gameplay {

struct Deposit {
    u64 id = 0; // also the scan instance
    std::string scannable;
    dvec3 direction{0.0}; // unit, planet surface frame
    f64 elevation = 0.0;  // metres
};

// Deposits within `radius` metres (straight line, on the reference sphere) of `centre`, ordered by id. Only the
// minerals of `world` lie there: "moon", "desert", "ice", or empty for the home planet.
[[nodiscard]] std::vector<Deposit> depositsNear(const PlanetSurface& surface, const Content& content,
                                                const dvec3& centre, f64 radius,
                                                const std::string& world = {});

} // namespace exo::gameplay
