#include "ecosystem/species.h"

#include "world/patch.h"

#include <cmath>
#include <map>
#include <set>
#include <sstream>

namespace exo::ecosystem {
namespace {

std::string trimmed(const std::string& s) {
    const auto first = s.find_first_not_of(" \t");
    if (first == std::string::npos) return {};
    return s.substr(first, s.find_last_not_of(" \t") - first + 1);
}

// "grassland:1, tundra:0.1"
Status parseBiomes(const std::string& text, Species& species) {
    std::istringstream list(text);
    std::string item;
    bool any = false;
    while (std::getline(list, item, ',')) {
        const auto colon = item.find(':');
        if (colon == std::string::npos) return Error{"biomes: expected name:share in '" + item + "'"};
        const std::string name = trimmed(item.substr(0, colon));
        Config number;
        number.set("v", trimmed(item.substr(colon + 1)));
        const f64 share = number.getFloat("v", -1.0);
        if (!(share >= 0.0 && share <= 1.0)) return Error{"biomes: share of '" + name + "' must be 0..1"};
        int biome = 0;
        while (biome < planet::kBiomeCount && name != planet::biomeName(static_cast<planet::Biome>(biome))) ++biome;
        if (biome == planet::kBiomeCount) return Error{"unknown biome '" + name + "'"};
        species.biomes[static_cast<size_t>(biome)] = share;
        any = true;
    }
    if (!any) return Error{"biomes: none given"};
    return Ok{};
}

} // namespace

Result<Bestiary> Bestiary::parse(const Config& config) {
    Bestiary out;
    const std::set<std::string> known{"body",     "activity", "density",    "group",     "biomes", "max_slope",
                                      "height",   "walk_speed", "run_speed", "roam",     "notice", "flee",
                                      "hunt"};
    // Keys are "population.level" or "species.grazer.density".
    std::set<std::string> names;
    for (const auto& [key, value] : config.values()) {
        const auto first = key.find('.'), last = key.rfind('.');
        const std::string group = key.substr(0, first);
        if (group == "population") {
            if (key != "population.level" && key != "population.enter" && key != "population.exit")
                return Error{"unknown setting '" + key + "'"};
        } else if (group == "species" && first != last) {
            if (!known.contains(key.substr(last + 1))) return Error{"unknown setting '" + key + "'"};
            names.insert(key.substr(first + 1, last - first - 1));
        } else {
            return Error{"unexpected entry '" + key + "'"};
        }
    }
    const i64 level = config.getInt("population.level", out.level);
    out.enter = config.getFloat("population.enter", out.enter);
    out.exit = config.getFloat("population.exit", out.exit);
    if (level < 0 || level > PatchId::kMaxLevel || !(out.enter > 0 && out.exit >= out.enter))
        return Error{"population: needs a level, and exit >= enter > 0"};
    out.level = static_cast<u8>(level);

    for (const std::string& name : names) { // a std::set, so sorted by name
        const std::string prefix = "species." + name + ".";
        const auto number = [&](const char* field, f64 fallback) { return config.getFloat(prefix + field, fallback); };
        Species s;
        s.name = name;
        const std::string body = config.getString(prefix + "body");
        if (body == "grazer") s.body = BodyPlan::Grazer;
        else if (body == "burrower") s.body = BodyPlan::Burrower;
        else if (body == "stalker") s.body = BodyPlan::Stalker;
        else return Error{prefix + "body must be grazer, burrower or stalker"};
        const std::string activity = config.getString(prefix + "activity", "day");
        if (activity != "day" && activity != "night") return Error{prefix + "activity must be day or night"};
        s.activity = activity == "day" ? Activity::Day : Activity::Night;
        s.density = number("density", 0);
        std::istringstream group(config.getString(prefix + "group", "1 1"));
        group.imbue(std::locale::classic());
        if (!(group >> s.groupMin >> s.groupMax) || s.groupMin < 1 || s.groupMax < s.groupMin || s.groupMax > 64)
            return Error{prefix + "group must be two numbers from 1 to 64, smallest first"};
        s.maxSlope = number("max_slope", s.maxSlope);
        s.height = number("height", s.height);
        s.walkSpeed = number("walk_speed", s.walkSpeed);
        s.runSpeed = number("run_speed", s.runSpeed);
        s.roam = number("roam", s.roam);
        s.notice = number("notice", s.notice);
        s.flee = number("flee", s.flee);
        s.hunt = number("hunt", s.hunt);
        if (!(s.density > 0 && std::isfinite(s.density))) return Error{prefix + "density must be above 0"};
        if (!(s.height > 0 && s.walkSpeed > 0 && s.runSpeed >= s.walkSpeed && s.roam >= 0 && s.flee >= 0 &&
              s.notice >= s.flee && s.maxSlope > 0))
            return Error{prefix + "needs height and speeds above 0, run >= walk and notice >= flee"};
        if (auto status = parseBiomes(config.getString(prefix + "biomes"), s); !status)
            return Error{prefix + status.error()};
        out.species.push_back(std::move(s));
    }
    if (out.species.empty()) return Error{"no species"};
    return out;
}

Result<Bestiary> Bestiary::load(const std::string& path) {
    auto config = Config::load(path);
    if (!config) return Error{config.error()};
    auto out = parse(*config);
    if (!out) return Error{path + ": " + out.error()};
    return out;
}

const Species* Bestiary::find(const std::string& name) const {
    for (const Species& s : species)
        if (s.name == name) return &s;
    return nullptr;
}

} // namespace exo::ecosystem
