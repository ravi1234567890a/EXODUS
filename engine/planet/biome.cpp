#include "planet/biome.h"

#include <algorithm>

namespace exo::planet {
namespace {

f64 ramp(f64 e0, f64 e1, f64 x) {
    const f64 t = std::clamp((x - e0) / (e1 - e0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

} // namespace

const char* biomeName(Biome biome) {
    static constexpr const char* kNames[kBiomeCount] = {
        "ocean floor", "beach",         "desert", "salt flat", "grassland", "temperate forest",
        "rainforest",  "boreal forest", "tundra", "ice",       "rock",      "volcanic"};
    return biome < Biome::Count ? kNames[static_cast<int>(biome)] : "unknown";
}

BiomeWeights classify(const BiomeInputs& in) {
    BiomeWeights out;
    const auto w = [&out](Biome b) -> f64& { return out.weight[static_cast<int>(b)]; };
    // Replaces a share of everything chosen so far, which keeps the total at 1.
    const auto cover = [&out, &w](Biome b, f64 amount) {
        if (amount == 0.0) return;
        for (f64& v : out.weight) v *= 1.0 - amount;
        w(b) += amount;
    };

    // Climate bands. Each threshold is above the last, so the differences are never negative and add up to 1.
    const f64 aboveIce = ramp(256, 263, in.temperature);
    const f64 aboveTundra = ramp(267, 273, in.temperature);
    const f64 aboveBoreal = ramp(276, 281, in.temperature);
    const f64 aboveTemperate = ramp(288, 293, in.temperature);
    const f64 boreal = aboveTundra - aboveBoreal, temperate = aboveBoreal - aboveTemperate, hot = aboveTemperate;
    const f64 notDry = ramp(0.24, 0.38, in.moisture), wet = ramp(0.52, 0.68, in.moisture);
    const f64 dry = 1.0 - notDry, middle = notDry - wet;

    w(Biome::Ice) = 1.0 - aboveIce;
    w(Biome::Tundra) = aboveIce - aboveTundra;
    w(Biome::BorealForest) = boreal * notDry;
    w(Biome::TemperateForest) = temperate * wet;
    w(Biome::Rainforest) = hot * wet;
    w(Biome::Grassland) = boreal * dry + (temperate + hot) * middle;
    w(Biome::Desert) = (temperate + hot) * dry;

    // Ground that overrides the climate. Snow still covers rock unless the slope is too steep to hold it.
    cover(Biome::SaltFlat, in.saltBasin * dry * hot * ramp(0.12, 0.04, in.steepness));
    const f64 bare = std::max(ramp(0.55, 0.95, in.steepness), in.mountain * ramp(0.3, 0.6, in.steepness));
    cover(Biome::Rock, bare * (0.35 + 0.65 * std::max(aboveIce, ramp(0.8, 1.3, in.steepness))));
    cover(Biome::Volcanic, in.volcanic * aboveIce);
    cover(Biome::Beach, ramp(12, 4, in.elevation) * ramp(0.35, 0.15, in.steepness) * aboveIce);
    cover(Biome::OceanFloor, ramp(-2, -10, in.elevation));
    return out;
}

void strongestFour(const BiomeWeights& all, u8 (&biomes)[4], f32 (&weights)[4]) {
    // Insertion into a list of five. Usually only two or three weights are not zero.
    int order[5] = {-1, -1, -1, -1, -1};
    f64 strength[5] = {};
    for (int biome = 0; biome < kBiomeCount; ++biome) {
        const f64 weight = all.weight[biome];
        if (weight <= strength[4]) continue;
        int at = 4;
        for (; at > 0 && weight > strength[at - 1]; --at) {
            strength[at] = strength[at - 1];
            order[at] = order[at - 1];
        }
        strength[at] = weight;
        order[at] = biome;
    }
    const f64 fifth = strength[4];
    f64 total = 0.0;
    for (int i = 0; i < 4; ++i) total += strength[i] - fifth;
    for (int i = 0; i < 4; ++i) {
        biomes[i] = static_cast<u8>(std::max(order[i], 0)); // unused entries have weight 0
        weights[i] = static_cast<f32>((strength[i] - fifth) / total);
    }
}

} // namespace exo::planet
