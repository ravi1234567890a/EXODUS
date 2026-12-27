#pragma once
// A star, its planets and their moons, all derived from one seed and built around the home planet the game already has.
//
// Distances are about a tenth of real ones (README.md), so that a fast ship can cross the system in minutes.
#include "universe/orbit.h"
#include "world/frames.h"
#include "world/planet.h"

#include <optional>
#include <string>
#include <vector>

namespace exo::universe {

struct Star {
    std::string name;
    f64 temperature = 0.0; // kelvin
    f64 luminosity = 0.0;  // the Sun is 1
    f64 radius = 0.0;      // metres, game scale
    f64 mu = 0.0;          // G times mass, m^3/s^2
    vec3 color{1.0f};      // linear RGB of its light, brightest channel 1
};

enum class BodyKind { Home, Scorched, Barren, Ice, GasGiant, Moon };

struct Body {
    std::string name;
    BodyKind kind = BodyKind::Barren;
    i32 parent = -1;     // index of the planet a moon circles; -1 circles the star
    Orbit orbit;         // about the parent, in system axes
    PlanetDesc desc;     // what the terrain and flight code need; its radius and gravity fix the body's pull
    f64 axialTilt = 0.0; // radians; the spin axis leans from +Y towards +Z
    bool landable = true;

    [[nodiscard]] f64 mu() const { return desc.surfaceGravity * desc.radius * desc.radius; }
};

struct StarSystem {
    Seed seed;
    Star star;
    std::vector<Body> bodies; // planets from the star outwards, each followed by its moons
    u32 home = 0;             // index of the home planet
    // The frozen world the game lands on: the innermost moon of the first gas giant. It has thin air.
    std::optional<u32> iceMoon;

    // The planet a moon circles; a planet itself.
    [[nodiscard]] u32 planetOf(u32 body) const {
        return bodies[body].parent >= 0 ? static_cast<u32>(bodies[body].parent) : body;
    }

    // Place and velocity relative to the star, in system axes.
    [[nodiscard]] OrbitState state(u32 body, f64 seconds) const;
    // Motion of the body's inertial frame (tilted, not spinning) inside its parent's: the parent planet's inertial
    // frame for a moon, the star's frame otherwise. For FrameTree::setMotion.
    [[nodiscard]] FrameMotion frameMotion(u32 body, f64 seconds) const;
    // Unit direction to the star as seen from the body's rotating surface frame: where the sun is in the sky.
    [[nodiscard]] dvec3 sunDirection(u32 body, f64 seconds) const;
    // Where `target`'s middle is, in metres from `observer`'s middle, in the observer's rotating surface frame.
    [[nodiscard]] dvec3 seenFrom(u32 observer, u32 target, f64 seconds) const;
    // Turns a direction or offset between system axes and a body's rotating surface frame.
    [[nodiscard]] dvec3 toSurface(u32 body, const dvec3& v, f64 seconds) const;
    [[nodiscard]] dvec3 fromSurface(u32 body, const dvec3& v, f64 seconds) const;
    // Sunlight at the body compared with the home planet at its mean distance.
    [[nodiscard]] f64 sunlight(u32 body, f64 seconds) const;
};

// A time in the first day at which the sun stands `elevation` radians above the horizon at `up` (a unit vector in the
// body's surface frame) and is still rising, or the nearest the sun comes to that.
[[nodiscard]] f64 morningTime(const StarSystem& system, u32 body, const dvec3& up, f64 elevation);

// The same seed and home planet give the same system on every machine. `home` is kept as it is.
[[nodiscard]] StarSystem generateSystem(Seed seed, const PlanetDesc& home);

} // namespace exo::universe
