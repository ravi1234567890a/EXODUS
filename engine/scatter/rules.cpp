#include "scatter/rules.h"

#include "world/patch.h"

#include <cmath>
#include <map>
#include <set>
#include <sstream>

namespace exo::scatter {
namespace {

constexpr std::array<const char*, kRanges> kRangeNames{"near", "middle", "far"};

std::string trimmed(const std::string& s) {
    const auto first = s.find_first_not_of(" \t");
    if (first == std::string::npos) return {};
    return s.substr(first, s.find_last_not_of(" \t") - first + 1);
}

// "boreal forest:1, tundra:0.1"
Status parseBiomes(const std::string& text, std::span<const char* const> names, Kind& kind) {
    std::istringstream list(text);
    std::string item;
    while (std::getline(list, item, ',')) {
        const auto colon = item.find(':');
        if (colon == std::string::npos) return Error{"biomes: expected name:share in '" + item + "'"};
        const std::string name = trimmed(item.substr(0, colon));
        Config number;
        number.set("v", trimmed(item.substr(colon + 1)));
        const f64 share = number.getFloat("v", -1.0);
        if (!(share >= 0.0 && share <= 1.0)) return Error{"biomes: share of '" + name + "' must be 0..1"};
        const int count = names.empty() ? planet::kBiomeCount : static_cast<int>(names.size());
        int biome = 0;
        while (biome < count && name != (names.empty() ? planet::biomeName(static_cast<planet::Biome>(biome))
                                                       : names[static_cast<size_t>(biome)]))
            ++biome;
        if (biome == count) return Error{"unknown biome '" + name + "'"};
        kind.biomes[static_cast<size_t>(biome)] = share;
    }
    return Ok{};
}

} // namespace

Result<Rules> Rules::parse(const Config& config, std::span<const char* const> biomeNames) {
    Rules rules;
    // Keys are "range.near.level" or "kind.fern.density".
    std::map<std::string, std::set<std::string>> kinds;
    const std::set<std::string> known{"range",      "gameplay",   "density",      "biomes",       "max_slope",
                                      "min_height", "max_height", "min_moisture", "max_moisture", "scale",
                                      "align",      "sink",       "clump_size",   "clump"};
    for (const auto& [key, value] : config.values()) {
        const auto first = key.find('.'), last = key.rfind('.');
        if (first == std::string::npos || first == last) return Error{"unexpected entry '" + key + "'"};
        const std::string group = key.substr(0, first), name = key.substr(first + 1, last - first - 1),
                          field = key.substr(last + 1);
        if (group == "kind") {
            if (!known.contains(field)) return Error{"unknown setting '" + key + "'"};
            kinds[name].insert(field);
        } else if (group != "range") {
            return Error{"unexpected section '" + group + "'"};
        }
    }

    for (size_t r = 0; r < kRanges; ++r) {
        const std::string prefix = std::string("range.") + kRangeNames[r] + ".";
        RangeRules& range = rules.ranges[r];
        const i64 level = config.getInt(prefix + "level", -1);
        range.band = {config.getFloat(prefix + "enter", -1), config.getFloat(prefix + "exit", -1)};
        range.priority = config.getFloat(prefix + "priority", 1.0);
        if (level < 0 || level > PatchId::kMaxLevel || !(range.band.enter > 0 && range.band.exit >= range.band.enter))
            return Error{prefix + ": needs level, and exit >= enter > 0"};
        range.level = static_cast<u8>(level);
    }

    for (const auto& [name, fields] : kinds) { // a std::map, so sorted by name
        const std::string prefix = "kind." + name + ".";
        const auto number = [&](const char* field, f64 fallback) { return config.getFloat(prefix + field, fallback); };
        Kind kind;
        kind.name = name;
        const std::string range = config.getString(prefix + "range");
        size_t r = 0;
        while (r < kRanges && range != kRangeNames[r]) ++r;
        if (r == kRanges) return Error{prefix + "range must be near, middle or far"};
        kind.range = static_cast<Range>(r);
        kind.gameplay = config.getBool(prefix + "gameplay", false);
        kind.density = number("density", 0);
        kind.maxSlope = number("max_slope", kind.maxSlope);
        kind.minHeight = number("min_height", kind.minHeight);
        kind.maxHeight = number("max_height", kind.maxHeight);
        kind.minMoisture = number("min_moisture", kind.minMoisture);
        kind.maxMoisture = number("max_moisture", kind.maxMoisture);
        std::istringstream scale(config.getString(prefix + "scale", "1 1"));
        scale.imbue(std::locale::classic());
        if (!(scale >> kind.minScale >> kind.maxScale) || !(kind.minScale > 0 && kind.maxScale >= kind.minScale))
            return Error{prefix + "scale must be two numbers, smallest first"};
        kind.align = number("align", 0);
        kind.sink = number("sink", 0);
        kind.clumpSize = number("clump_size", 0);
        kind.clump = number("clump", 0);
        if (!(kind.density > 0 && std::isfinite(kind.density))) return Error{prefix + "density must be above 0"};
        if (!(kind.align >= 0 && kind.align <= 1 && kind.clump >= 0 && kind.clump <= 1 && kind.clumpSize >= 0))
            return Error{prefix + "align and clump must be 0..1"};
        if (auto status = parseBiomes(config.getString(prefix + "biomes"), biomeNames, kind); !status)
            return Error{prefix + status.error()};
        rules.kinds.push_back(std::move(kind));
    }
    if (rules.kinds.empty()) return Error{"no kinds"};
    return rules;
}

Result<Rules> Rules::load(const std::string& path, std::span<const char* const> biomeNames) {
    auto config = Config::load(path);
    if (!config) return Error{config.error()};
    auto rules = parse(*config, biomeNames);
    if (!rules) return Error{path + ": " + rules.error()};
    return rules;
}

} // namespace exo::scatter
