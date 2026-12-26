#pragma once
// What can be scattered over a planet, read from a data file in assets/scatter.
#include "core/config.h"
#include "planet/biome.h"
#include "streaming/hysteresis.h"

#include <array>
#include <span>
#include <string>
#include <vector>

namespace exo::scatter {

enum class Range : u8 { Near, Middle, Far };
inline constexpr size_t kRanges = 3;

struct RangeRules {
    u8 level = 0;                   // cube-sphere level of this range's cells
    streaming::HysteresisBand band; // metres from the camera
    f64 priority = 1.0;             // streaming priority of a cell at the camera; falls to 0 at the exit distance
};

struct Kind {
    std::string name; // stable: ids and the renderer's choice of mesh depend on it
    Range range = Range::Near;
    bool gameplay = false;                         // can be scanned, collected or collided with
    f64 density = 0.0;                             // per square kilometre where fully suitable
    std::array<f64, planet::kBiomeCount> biomes{}; // share of the density in each biome, 0..1
    f64 maxSlope = 100.0;                          // rise over run
    f64 minHeight = -1e9, maxHeight = 1e9;         // metres above sea level
    f64 minMoisture = 0.0, maxMoisture = 1.0;
    f64 minScale = 1.0, maxScale = 1.0;
    f64 align = 0.0;     // 0 stands upright, 1 follows the ground
    f64 sink = 0.0;      // metres per unit of scale that the object sits in the ground
    f64 clumpSize = 0.0; // metres between patches; 0 spreads evenly
    f64 clump = 0.0;     // 0 even, 1 bare ground between patches
};

struct Rules {
    std::array<RangeRules, kRanges> ranges;
    std::vector<Kind> kinds; // sorted by name

    // `biomeNames` are the names of the surface's biome table, at most planet::kBiomeCount of them; empty means the
    // Earth-like table.
    static Result<Rules> parse(const Config& config, std::span<const char* const> biomeNames = {});
    static Result<Rules> load(const std::string& path, std::span<const char* const> biomeNames = {});
};

} // namespace exo::scatter
