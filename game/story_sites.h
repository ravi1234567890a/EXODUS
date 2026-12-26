#pragma once
// The sites the mission files ask for, in the form the planet's site placement takes.
#include "gameplay/content.h"
#include "planet/sites.h"

namespace exo::game {

[[nodiscard]] inline std::vector<planet::SiteRequest> siteRequests(const gameplay::Content& content) {
    std::vector<planet::SiteRequest> out;
    for (const gameplay::Site& s : content.sites)
        out.push_back({.id = s.id,
                       .biomes = s.biomes,
                       .minElevation = s.minElevation,
                       .maxElevation = s.maxElevation,
                       .maxSlope = s.maxSlope,
                       .minDistance = s.minDistance,
                       .maxDistance = s.maxDistance,
                       .minSpacing = s.minSpacing,
                       .padRadius = s.padRadius,
                       .view = s.view});
    return out;
}

} // namespace exo::game
