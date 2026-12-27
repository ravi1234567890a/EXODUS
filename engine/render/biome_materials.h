#pragma once
// Reads assets/terrain/*.biomes, the table that gives every biome its materials.
#include "render/renderer.h"

#include <span>
#include <string>
#include <vector>

namespace exo::render {

struct BiomeMaterialNames {
    std::string flat, steep;
    f32 slopeStart = 0, slopeEnd = 0;
    // "color" and "steep_color": linear, shown where a material's texture is missing. Optional.
    std::optional<vec3> flatColor, steepColor;
};
// One entry per name, in that order. A biome without a section, and a section without a biome, is an error.
Result<std::vector<BiomeMaterialNames>> parseBiomeMaterials(const Config& config,
                                                            std::span<const std::string> biomeNames);

// Adds the materials as streamed ones and sets them on renderer.terrain(). Between beginFrame and endFrame.
// Returns what it added, for the caller to remove once the terrain is drawn with others or not at all.
// Missing texture files are not an error; they are reported and drawn plain.
Result<std::vector<MaterialHandle>> loadBiomeMaterials(Renderer& renderer, const std::string& assetDirectory,
                                                       const std::string& file,
                                                       std::span<const std::string> biomeNames);

} // namespace exo::render
