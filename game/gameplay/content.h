#pragma once
// Everything the rules know about the game, read from game/data/*.ini. Names, dialogue, missions, factions and
// tuning live there, so that changing them needs no code.
#include "core/result.h"
#include "core/types.h"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace exo::gameplay {

// Biome names in the order of the indices in SurfaceSample::biomes (engine/planet/biome.h). A test keeps them equal.
inline constexpr const char* kBiomeNames[] = {
    "ocean floor", "beach",         "desert", "salt flat", "grassland", "temperate forest",
    "rainforest",  "boreal forest", "tundra", "ice",       "rock",      "volcanic"};
inline constexpr int kBiomeNameCount = static_cast<int>(std::size(kBiomeNames));
// The same for the other worlds that have something to find (engine/planet/crater_surface.h, desert_surface.h,
// ice_surface.h).
inline constexpr const char* kMoonBiomeNames[] = {"regolith", "ejecta"};
inline constexpr const char* kDesertBiomeNames[] = {"dunes", "plain", "rock", "salt"};
inline constexpr const char* kIceBiomeNames[] = {"snowfield", "sea ice", "rock", "moraine"};

// Something that happens once: a reward, a consequence, a line of radio. Written as "verb subject amount".
struct Effect {
    enum class Type { Credits, Give, Take, Standing, Flag, Upgrade, Radio, Offer, Heat, Debt, ClearHeat };
    Type type = Type::Flag;
    std::string subject; // item, faction, flag, upgrade, radio line or choice; empty for credits, debt, heat and clear_heat
    i64 amount = 0;
};

// One condition of an objective. "State" conditions look at what is true now, so work done early still counts.
// "Event" conditions (on ...) count only while the objective is open and its state conditions hold.
struct Task {
    enum class Type { Has, Upgrade, Flag, Scanned, ScannedKind, OnEvent };
    Type type = Type::Flag;
    std::string subject;
    i64 count = 1;
};

struct Item {
    std::string name;
    i64 bulk = 1;       // cargo space for one unit
    bool story = false; // never lost when caught
};

struct Scannable {
    std::string name;
    std::string kind;       // "mineral", "creature", "plant", "wreck", ...
    f64 range = 40.0;       // metres, before upgrades
    f64 seconds = 2.0;      // holding the scanner
    i64 credits = 0;        // paid for the first discovery
    std::string item;       // what a deposit of this yields; empty if nothing can be collected
    i64 yield = 0;          // units per deposit
    f64 density = 0.0;      // chance per deposit cell, 0..1
    std::vector<u8> biomes; // where deposits occur, as indices into that world's biome names
    std::string world;      // "moon", "desert" or "ice"; empty is the home planet
};

struct Faction {
    std::string name;
    i64 start = 0; // score, -100..100
};

struct Objective {
    std::string id;
    std::string title;
    std::string hint;
    i64 order = 0;
    std::vector<std::string> after; // objectives that must be done first
    std::vector<Task> tasks;
    std::vector<Effect> effects;
};

// A thing in the world the player can use once: a ship's log, a hatch, a cargo lock.
struct Interactable {
    std::string prompt;
    std::string site;      // where it is, by the id the planet's site placement uses
    std::string requires_; // upgrade needed, or empty
    std::vector<Effect> effects;
};

// A place the story needs on the planet: what ground it wants, and what stands there. The planet code finds it.
struct Site {
    std::string id;
    i64 order = 0;      // the lowest is the landing area, which distances are measured from
    std::string name;   // shown to the player
    std::string model;  // assets/models/<model>.emodel, with its anchors in assets/models_anchors.ini; may be empty
    std::string scan;   // scannable id of what stands there, or empty
    std::vector<u8> biomes;
    f64 minElevation = 1.0, maxElevation = 1e9; // metres
    f64 maxSlope = 0.2;                         // rise over run
    f64 minDistance = 0.0, maxDistance = 0.0;   // metres from the landing area
    f64 minSpacing = 0.0;                       // metres from every other site
    f64 padRadius = 30.0;                       // metres of level ground
    bool view = false;                          // the landing area only: choose one with a view to the north
    i64 wardens = 0;                            // guards, posted at the model's guard_1.. anchors
};

struct Recipe {
    std::string name;
    std::vector<Effect> cost; // Take effects
    std::vector<Effect> effects;
};

struct ChoiceOption {
    std::string id;
    std::string label;
    std::vector<Effect> effects;
};
struct Choice {
    std::string prompt;
    std::vector<ChoiceOption> options;
};

// Something a faction does for the player, as often as wanted: what it takes depends on where they stand.
struct Service {
    enum class Where { Ship, Chased }; // on foot at the ship, or anywhere while wanted
    std::string faction;
    std::string label;
    Where where = Where::Ship;
    int atLeast = 2;          // worst standing they will deal with: 0 hunted .. 4 family
    int atMost = 4;           // best standing it is still offered at, for favours that mend things
    std::vector<Effect> cost; // 'take' effects, and 'credits' as a price
    std::vector<Effect> effects;
};

// Work that can be taken again and again, one at a time. Done, it is paid for on coming back to the ship.
struct Job {
    enum class Goal {
        Salvage, // pull a crate out of the wreck at `target` (a site), then bring it home
        Scan     // scan `count` things of kind `target` not scanned before
    };
    std::string faction; // who asks; they must be willing to deal with the player
    std::string label;
    std::string after; // upgrade needed before it is offered, or empty
    Goal goal = Goal::Salvage;
    std::string target;
    i64 count = 1;
    i64 heat = 0; // raised when the crate is pulled
    std::vector<Effect> effects;
};

// Something the relay station buys. The price moves from one market period to the next, and falls as more is sold.
struct Trade {
    i64 price = 0; // credits a unit, on average
    i64 swing = 0; // percent either way, a new draw each market period
    i64 lot = 1;   // units sold at a time
};

// Work from the station's board. Accepted one at a time and paid at the station.
struct Contract {
    enum class Goal {
        Deliver, // hand over `count` units of item `target`
        Scan     // scan `count` things of kind `target` not scanned before
    };
    std::string faction; // who asks; they must be willing to deal with the player
    std::string label;   // "%n" is replaced by the number asked for
    Goal goal = Goal::Deliver;
    std::string target;
    i64 count = 1;
    std::vector<Effect> effects; // credits, debt and item counts grow with the size of the contract
};

// A relay station reached by radio from orbit: market, contract board and the collector of the debt.
struct Station {
    std::string name;            // empty when the data has no station
    std::string opens;           // story flag needed before it answers
    f64 marketSeconds = 600.0;   // of play: how often prices and the board change
    i64 boardSize = 3;           // contracts offered at once
    i64 sizes = 3;               // a contract asks for 1 to this many times its base amount
    i64 payment = 1000;          // credits, the smaller of the two ways to pay the debt
    std::vector<Effect> cleared; // applied once, when the debt is gone
};

// A ship the player can fly: the one the game starts with, or one the station sells.
struct ShipType {
    std::string name;
    std::string about;   // a few words for the shipyard
    std::string model;   // assets/models/<model>.emodel
    std::string faction; // who sells it; they must be willing to deal with the player
    bool starter = false;
    i64 price = 0;
    i64 cargo = 0;  // hold size; 0 is the tuning's cargo_capacity
    f64 speed = 1.0;  // times the assisted speed limit
    f64 armour = 1.0; // damage is divided by this
};

// Someone met at the station who joins the crew for a price, once the debt is paid.
struct CrewMember {
    enum class Goal {
        Deliver, // hand over `count` units of item `target`
        Scan,    // have scanned `count` things of kind `target`, ever
        Pay      // `count` credits
    };
    std::string name, role;
    std::string faction; // theirs; it must be willing to deal with the player
    std::string perk;    // what having them aboard does, for the list
    Goal goal = Goal::Pay;
    std::string target;
    i64 count = 1;
    f64 scanRange = 1.0, speed = 1.0; // multipliers
    f64 escape = 1.0;                 // times how long it takes to lose the Wardens
    i64 cargo = 0;                    // added to the hold
};

struct RadioLine {
    std::string speaker;
    std::string text;
};

struct HeatLevel {
    enum class Escape { Unseen, Hidden, Distance };
    Escape escape = Escape::Unseen;
    f64 seconds = 10.0; // unseen (or unseen and in cover) for this long
    f64 distance = 0.0; // metres from where last seen, for Distance
    f64 speed = 5.0;    // metres a second that Wardens chase at
    i64 drones = 0;     // sent after the player, on top of the Wardens that guard the place
    bool air = false;   // a fast hunter follows the ship too
};

struct Tuning {
    i64 cargoCapacity = 100;
    i64 startCredits = 0;
    i64 distrustedBelow = -20; // standing thresholds: hunted, distrusted, neutral, trusted, family
    i64 huntedBelow = -60;
    i64 trustedFrom = 20;
    i64 familyFrom = 60;
    f64 depositCell = 120.0;   // metres
    f64 depositMaxSlope = 0.6; // rise over run
    // Wardens. They see `wardenSight` metres ahead, and anything within `wardenNotice` whichever way they face.
    f64 wardenSight = 40.0, wardenNotice = 6.0, wardenHalfAngle = 60.0; // metres, metres, degrees
    f64 wardenDetect = 1.5; // seconds in view before the alarm
    f64 wardenWake = 4.0;   // seconds after an alarm before they move
    f64 wardenCatch = 2.0;  // metres
    f64 wardenReturn = 3.0; // metres a second back to the post
    f64 airSight = 300.0, airSpeed = 60.0; // the hunter that follows the ship: metres, metres a second
    // A faction that hunts the player sends someone this often, from this far, at this speed.
    f64 hunterEvery = 90.0, hunterDistance = 80.0, hunterSpeed = 5.0; // seconds, metres, metres a second
    f64 trustedBonus = 0.25, familyBonus = 0.5; // better prices: this much off what is paid, on to what is earned
    std::vector<Effect> start; // applied to a new game
};

struct Content {
    Tuning tuning;
    std::map<std::string, Item> items;
    std::map<std::string, Scannable> scannables;
    std::map<std::string, Faction> factions;
    std::vector<Objective> objectives; // by `order`
    std::map<std::string, Interactable> interactables;
    std::vector<Site> sites; // by `order`
    std::map<std::string, Recipe> recipes;
    std::map<std::string, Choice> choices;
    std::map<std::string, Service> services;
    std::map<std::string, Job> jobs;
    Station station;
    std::map<std::string, ShipType> ships;
    std::map<std::string, CrewMember> crew;
    std::map<std::string, Trade> trades; // by item id
    std::map<std::string, Contract> contracts;
    std::map<std::string, RadioLine> radio;
    std::vector<HeatLevel> heat;                 // [0] is level 1
    std::map<std::string, std::string> upgrades; // id -> name

    // An item that is only found away from the home planet.
    [[nodiscard]] bool offWorld(const std::string& item) const;

    // Parses the files' text and checks that every reference leads somewhere.
    static Result<Content> parse(const std::vector<std::string_view>& files);
    // Reads every *.ini in the directory, in name order.
    static Result<Content> load(const std::string& directory);
};

} // namespace exo::gameplay
