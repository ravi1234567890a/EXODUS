#pragma once
// What makes one world different to be on from another: what drifts in its air, what flies over it, and what people
// have put down there. Read from assets/places/places.ini. No window or GPU code, so it is tested on its own.
#include "core/config.h"
#include "core/result.h"
#include "core/types.h"
#include "world/frames.h"

#include <map>
#include <string>
#include <vector>

namespace exo::place {

// Small things carried on the air round the player: seeds, blown sand, snow.
struct Motes {
    u32 count = 0;
    f64 size = 0.01;       // metres
    vec3 colour{0.5f};     // linear
    dvec3 wind{0.0};       // metres a second: east, north, up
    f64 nightGlow = 0.0;   // above 0 they shine after dark, as fireflies do
};

struct Traffic {
    std::string model;     // assets/models/<model>.emodel
    u32 count = 1;
    f64 height = 300.0;    // metres: above the ground, or for a circling craft above what it circles
    f64 reach = 3000.0;    // metres: half the length of a straight pass, or the radius of a circle
    f64 speed = 40.0;      // metres a second
    f64 scale = 1.0;
    bool circles = false;
};

struct Prop {
    std::string model;
    f64 east = 0.0, north = 0.0; // metres from the middle of the outpost
    f64 yaw = 0.0;               // radians, turning from north towards east
    f64 lift = 0.0;              // metres above the ground
};

struct Light {
    dvec3 at{0.0};         // metres east, north and up of the middle; for the station, its model's own axes
    vec3 colour{1.0f};
    f64 period = 0.0;      // seconds; 0 is steady
    f64 share = 0.5;       // of each period that it is lit
    f64 size = 0.3;        // metres
};

struct Place {
    Motes motes;
    std::vector<Traffic> traffic;
    bool outpost = false;              // props and lights stand at outpostSites(), not at the starting place
    f64 east = 0.0, north = 0.0;       // metres from the parking spot at a site to the middle of its outpost
    std::vector<Prop> props;
    std::vector<Light> lights;
};

// Sections are world names: home, moon, desert, ice, station. A missing section is an empty place.
[[nodiscard]] Result<std::map<std::string, Place>> parsePlaces(const Config& config);
[[nodiscard]] Result<std::map<std::string, Place>> loadPlaces(const std::string& path);

// Where a world without a story has its outposts: the same six directions on each, round the low latitudes, so that
// one is always in daylight and a saved game finds them where it left them.
[[nodiscard]] std::vector<dvec3> outpostSites();
// The site to arrive at: the one where the sun stands nearest to half way up the sky.
[[nodiscard]] dvec3 arrivalSite(const dvec3& sun);

// Where a craft is `seconds` into the game, from what it flies over, as east, north and up, and the way it is heading.
struct Flight {
    dvec3 offset{0.0};
    dvec3 heading{0.0, 1.0, 0.0};
};
[[nodiscard]] Flight flightAt(const Traffic& traffic, u32 index, f64 seconds);

[[nodiscard]] bool lit(const Light& light, u32 index, f64 seconds);

// Motes kept in a box that travels with the eye: one that drifts out of a side comes back in at the other.
class Drift {
public:
    static constexpr f64 kHalf = 14.0; // metres from the eye to a side of the box

    void create(u32 count, u64 seed);
    void update(const dvec3& velocity, f64 delta); // in whatever axes the eye is given in
    [[nodiscard]] u32 count() const { return static_cast<u32>(m_seeds.size()); }
    [[nodiscard]] dvec3 position(u32 index, const dvec3& eye) const;

private:
    std::vector<dvec3> m_seeds;
    dvec3 m_moved{0.0};
    f64 m_time = 0.0;
};

} // namespace exo::place
