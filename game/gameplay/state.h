#pragma once
// Everything a save holds: the planet's seed plus what the player has changed. Plain data with no rules in it.
#include "core/types.h"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace exo::gameplay {

struct Discovery {
    std::string customName; // empty until the player names it
    dvec3 direction{0.0};   // where it was first scanned, planet surface frame
    f64 playTime = 0.0;     // seconds into the game
    i64 count = 0;          // how many have been scanned
};

// The ship as the spaceflight code last reported it, in the named reference frame.
struct ShipRecord {
    std::string frame = "planet_surface";
    dvec3 position{0.0};
    dvec3 velocity{0.0};
    dquat orientation{1.0, 0.0, 0.0, 0.0};
    dvec3 angularVelocity{0.0};
    f64 throttle = 0.0;
    bool gearDown = false;
    bool assist = true;
    bool landed = false;
    bool placed = false; // false until the flight code has reported; place a new ship instead of restoring this
    f64 hull = 1.0;      // 0..1
    f64 fuel = 1.0;      // 0..1
};

struct PlayerRecord {
    bool onFoot = false;
    dvec3 position{0.0};        // planet surface frame
    f64 yaw = 0.0, pitch = 0.0; // radians; yaw is east of north, as flight::Ship::placeAbove takes it
};

// The hover bike as it was left. It is brought along as soon as it is owned and not yet placed.
struct BikeRecord {
    bool placed = false;
    dvec3 position{0.0};        // planet surface frame
    dvec3 facing{0.0, 0.0, -1.0};
};

struct HeatState {
    i64 level = 0;
    f64 timer = 0.0; // seconds the current escape condition has held
};

struct GameState {
    u64 planetSeed = 0;  // the home planet's, on whichever body the game is saved
    std::string body;    // the name of the body the player is at; empty is the home planet
    u32 generatorVersion = 0; // of the planet generator that made this world
    f64 playTime = 0.0;       // seconds
    i64 credits = 0;
    i64 debt = 0;                       // credits still owed
    std::map<std::string, i64> cargo;   // carried; lost on capture
    std::map<std::string, i64> storage; // on the ship; safe
    std::set<std::string> upgrades;
    std::set<std::string> flags;
    std::set<std::string> used;                          // interactables
    std::set<std::string> completed;                     // objectives
    std::map<std::string, std::vector<i64>> eventCounts; // objective -> one count per task
    std::map<std::string, i64> standing;                 // faction -> -100..100
    std::map<std::string, Discovery> discoveries;        // by scannable id
    std::set<u64> scanned;                               // instances, so that one rock is not counted twice
    std::set<u64> collected;                             // deposits already taken
    std::set<std::string> offered;                       // choices waiting for an answer
    std::map<std::string, std::string> chosen;           // choice -> option
    std::vector<std::string> radio;                      // lines heard, oldest first
    std::string job;     // the job taken, or empty
    i64 jobProgress = 0; // towards what it asks
    // The relay station. What was sold and which contracts are used up are forgotten when the market moves on.
    i64 marketPeriod = 0;
    std::map<std::string, i64> sold;     // item -> units sold this period
    std::set<std::string> contractsDone; // taken this period
    std::string contract;                // the contract taken, or empty
    i64 contractSize = 1;                // times its base amount
    i64 contractProgress = 0;            // scans made
    std::string hullType;              // the ship flown, by id; empty is the starter
    std::set<std::string> ownedShips;  // bought, besides the starter
    std::set<std::string> crew;        // who has joined
    HeatState heat;
    ShipRecord ship;
    PlayerRecord player;
    BikeRecord bike;
    f64 skyTime = -1.0; // the star system's clock, seconds; negative if the save holds none
};

} // namespace exo::gameplay
