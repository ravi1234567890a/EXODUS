#pragma once
// The biome table of an Earth-like planet, and how climate and terrain choose from it.
#include "core/types.h"

namespace exo::planet {

// Indices stored in SurfaceSample::biomes. Saves and material tables use them: append, never reorder.
enum class Biome : u8 {
    OceanFloor,
    Beach,
    Desert,
    SaltFlat,
    Grassland,
    TemperateForest,
    Rainforest,
    BorealForest,
    Tundra,
    Ice,
    Rock,
    Volcanic,
    Count
};
inline constexpr int kBiomeCount = static_cast<int>(Biome::Count);
[[nodiscard]] const char* biomeName(Biome biome);

struct BiomeInputs {
    f64 elevation = 0.0;   // metres above sea level
    f64 temperature = 0.0; // kelvin
    f64 moisture = 0.0;    // 0..1
    f64 steepness = 0.0;   // rise over run
    f64 mountain = 0.0;    // 0..1, how much of the relief is mountain range
    f64 volcanic = 0.0;    // 0..1
    f64 saltBasin = 0.0;   // 0..1
    f64 freshBed = 0.0;    // 0..1, under a river or lake: bare sand and gravel
    f64 footprint = 0.0;   // metres of ground this sample stands for; bands narrower than that fade; 0 for a point
};

struct BiomeWeights {
    f64 weight[kBiomeCount] = {}; // each 0..1, together 1
};
// Smooth in every input, so borders between biomes are blends and never lines.
[[nodiscard]] BiomeWeights classify(const BiomeInputs& in);

// The four strongest, renormalised. The fifth weight is subtracted from each first; without that, a biome entering
// or leaving the top four would make the blend jump.
void strongestFour(const BiomeWeights& all, u8 (&biomes)[4], f32 (&weights)[4]);

} // namespace exo::planet
