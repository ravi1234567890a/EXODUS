#pragma once
// The animals of a planet, read from a data file in assets/ecosystem. A species' name is also the id that gameplay
// scans it by (game/data/discoveries.ini).
#include "core/config.h"
#include "planet/biome.h"

#include <array>
#include <string>
#include <vector>

namespace exo::ecosystem {

enum class BodyPlan : u8 { Grazer, Burrower, Stalker };
enum class Activity : u8 { Day, Night };

struct Species {
    std::string name; // stable: ids and saves depend on it
    BodyPlan body = BodyPlan::Grazer;
    Activity activity = Activity::Day; // day animals sleep or hide at night; night animals hide by day and in calm
    f64 density = 0.0;                 // groups per square kilometre where fully suitable
    u32 groupMin = 1, groupMax = 1;
    std::array<f64, planet::kBiomeCount> biomes{}; // share of the density in each biome, 0..1
    f64 maxSlope = 0.6;                            // rise over run it will walk on
    f64 height = 1.0;                              // metres at the shoulder of an adult
    f64 walkSpeed = 1.0, runSpeed = 5.0;           // m/s
    f64 roam = 30.0;                               // metres a group wanders from its home
    f64 notice = 40.0;                             // metres: it looks up at someone on foot this close
    f64 flee = 20.0;                               // metres: it runs (or digs in) when they are this close
    f64 hunt = 0.0;                                // metres: it stalks the player within this; 0 never does
};

struct Bestiary {
    u8 level = 12;                  // cube-sphere level of the cells that populations are drawn in
    f64 enter = 400.0, exit = 500.0; // metres: a group comes to life inside `enter` and is dropped beyond `exit`
    std::vector<Species> species;    // sorted by name

    static Result<Bestiary> parse(const Config& config);
    static Result<Bestiary> load(const std::string& path);
    [[nodiscard]] const Species* find(const std::string& name) const;
};

} // namespace exo::ecosystem
