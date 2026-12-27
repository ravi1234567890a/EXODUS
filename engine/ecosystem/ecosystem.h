#pragma once
// The animals near the player: they graze, keep together, take fright, sleep and hunt. CPU only; a renderer draws
// what animals() lists and gameplay asks spot() what the scanner points at.
//
// Where animals live is part of the world (population.h). What they are doing right now is not saved: a group that
// comes back to life starts again at its home.
#include "ecosystem/population.h"

#include <map>
#include <span>
#include <unordered_map>

namespace exo::ecosystem {

enum class State : u8 {
    Idle,
    Graze,
    Walk,
    Alert, // has noticed someone and is watching
    Flee,
    Sleep,
    Hidden, // underground or out of sight: not drawn, cannot be scanned
    Stalk,
    Charge
};

struct Animal {
    u64 id = 0;
    u64 group = 0;
    u16 species = 0;
    dvec3 position{0.0}; // on the ground, planet surface frame
    dvec3 heading{0.0};  // unit, level with the ground
    f64 speed = 0.0;     // m/s
    f64 scale = 1.0;     // of the species' size
    State state = State::Idle;
    f64 stride = 0.0;  // radians, advances with the distance walked
    f64 dug = 0.0;     // burrowers: 0 above ground, 1 gone
    f64 timer = 0.0;   // seconds left in this state
    dvec3 goal{0.0};
    u64 draws = 0;     // random numbers used, so that each decision gets a new one
};

// Someone the animals can notice.
struct Observer {
    dvec3 position{0.0}; // planet surface frame
    f64 loudness = 1.0;  // scales every species' distances: 1 on foot, more for a running player or a ship
    bool prey = true;    // night hunters stalk it; false for a ship
};

struct Sky {
    dvec3 sunDirection{0, 1, 0}; // planet surface frame
    bool storm = false;
};

struct Event {
    enum class Type { Alarm, Attack }; // a group bolted; a hunter reached the player
    Type type = Type::Alarm;
    u64 animal = 0;
    u16 species = 0;
};

struct Sighting {
    u64 instance = 0;
    u16 species = 0;
    f64 distance = 0.0;   // metres from the eye
    dvec3 direction{0.0}; // planet surface frame, unit direction from the planet's centre
};

struct Footprint {
    dvec3 position{0.0}; // on the ground, planet surface frame
    dvec3 heading{0.0};
    f64 size = 0.2; // metres across
};

class Ecosystem {
public:
    // `surface` must outlive the ecosystem.
    Ecosystem(const PlanetSurface& surface, Bestiary bestiary);

    // Advances by fixed steps of kStep, so behaviour does not depend on the frame rate. At most kMaxSteps a call.
    void update(f64 seconds, const Observer& observer, const Sky& sky);

    [[nodiscard]] const Bestiary& bestiary() const { return m_bestiary; }
    [[nodiscard]] const std::vector<Animal>& animals() const { return m_animals; }
    [[nodiscard]] std::vector<Event> takeEvents() { return std::exchange(m_events, {}); }

    // The animal nearest the middle of the view, within `range` metres of the eye and `cone` radians of `forward`.
    // `keep` is the instance being scanned: while it is in the cone and range it wins, so that another animal
    // crossing in front of the aim does not start the scan over.
    [[nodiscard]] bool spot(const dvec3& eye, const dvec3& forward, f64 range, f64 cone, Sighting& out,
                            u64 keep = 0) const;

    // A herd's trail from where it grazes to somewhere worth finding, both unit directions. A group of the species
    // lives at `from` for as long as the trail exists, and footprints lead from there to `to`.
    bool addTrail(const std::string& species, const dvec3& from, const dvec3& to);
    // The footprints within `radius` metres of `position`: the trails', and those a hunter leaves around its lair,
    // which are there by day too.
    void footprints(const dvec3& position, f64 radius, std::vector<Footprint>& out) const;

    // A group that lives at a chosen spot, for story places and tests.
    bool addGroup(const std::string& species, const dvec3& home, u32 size);

    static constexpr f64 kStep = 1.0 / 30.0;
    static constexpr int kMaxSteps = 5;

private:
    struct Live {
        Group group;
        dvec3 anchor{0.0}; // where the group is grazing now, planet surface frame
        dvec3 goal{0.0};
        f64 timer = 0.0;
        f64 alarm = 0.0; // seconds of fright left
        dvec3 danger{0.0};
        u64 draws = 0;
    };
    struct Trail {
        u16 species = 0;
        dvec3 from{0.0}, to{0.0};
    };

    // Where the print with this key lies, found on first use: asking the surface for its height is slow.
    template <typename Find> dvec3 printGround(u64 key, const Find& find) const {
        if (const auto found = m_printGround.find(key); found != m_printGround.end()) return found->second;
        if (m_printGround.size() >= 4096) m_printGround.clear(); // far more than are ever in range at once
        return m_printGround.emplace(key, find()).first->second;
    }
    void populateAround(const dvec3& position);
    void wake(const Group& group);
    void step(const Observer& observer, const Sky& sky);
    void think(Animal& a, Live& live, const Observer& observer, bool active);
    void hunt(Animal& a, Live& live, const Observer& observer);
    [[nodiscard]] dvec3 ground(const dvec3& direction) const;
    [[nodiscard]] dvec3 offset(const dvec3& from, f64 bearing, f64 metres) const; // a point on the ground
    [[nodiscard]] f64 roll(u64 id, u64& draws) const;

    const PlanetSurface& m_surface;
    Bestiary m_bestiary;
    std::map<u64, Live> m_live; // by group id; ordered so that steps run in one order
    std::vector<Animal> m_animals;
    std::unordered_map<u64, std::vector<Group>> m_cells; // cache of populate(), by PatchId::key
    std::vector<Group> m_placed;                         // trail herds and addGroup()
    std::vector<Trail> m_trails;
    mutable std::unordered_map<u64, dvec3> m_printGround; // by trail and step, or by lair and print
    std::vector<Event> m_events;
    f64 m_time = 0.0; // not yet stepped
    u64 m_placedCount = 0;
};

} // namespace exo::ecosystem
