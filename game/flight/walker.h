#pragma once
// The player on foot: walks, runs and jumps on a planet's terrain, in its rotating surface frame, where the ground
// stands still. No window, input device or GPU in here.
#include "core/types.h"
#include "physics/collider.h"
#include "world/planet.h"

#include <span>

namespace exo::flight {

// Something to walk around or stand on: an upright cylinder, such as a rock or part of the ship.
struct Obstacle {
    dvec3 base{0.0}; // middle of its foot, planet surface frame
    f64 radius = 0.0, height = 0.0;
};

// Something with a shape of its own to walk into or on, such as a wreck.
struct Hull {
    const physics::Collider* collider = nullptr; // model space; must outlive its use here
    dvec3 position{0.0};                         // the model's origin, planet surface frame
    dquat orientation{1.0, 0.0, 0.0, 0.0};
};

struct WalkInput {
    f64 forward = 0, right = 0; // -1..1
    bool run = false;
    bool jump = false;
};

class Walker {
public:
    static constexpr f64 kEyeHeight = 1.7;
    static constexpr f64 kRadius = 0.35;
    static constexpr f64 kWalkSpeed = 4.0, kRunSpeed = 7.5; // m/s
    static constexpr f64 kJumpSpeed = 4.2;                  // m/s
    static constexpr f64 kStepHeight = 0.45;                // ledges no higher than this are walked onto
    static constexpr f64 kSteepest = 1.0;                   // rise over run that can still be climbed
    static constexpr f64 kWadeDepth = 1.2;                  // metres of water; there is no swimming yet

    // `surface` must outlive the walker.
    explicit Walker(const PlanetSurface& surface) : m_surface(surface) {}

    // Stands the walker on the ground under `position`, looking along `facing` (any vector not straight up).
    void place(const dvec3& position, const dvec3& facing, f64 pitch = 0.0);
    // Turns the head, radians: x to the left, y up.
    void turn(glm::dvec2 by);
    // One fixed step.
    void step(const WalkInput& input, std::span<const Obstacle> obstacles, f64 dt,
              std::span<const Hull> hulls = {});

    [[nodiscard]] const dvec3& feet() const { return m_feet; }
    // Where the eyes are `alpha` (0..1) of the way from the previous step to this one.
    [[nodiscard]] dvec3 eye(f64 alpha = 1.0) const;
    [[nodiscard]] dquat orientation() const; // looks along its -Z
    [[nodiscard]] dvec3 facing() const { return m_heading; } // level
    [[nodiscard]] bool grounded() const { return m_grounded; }

private:
    // Pushes the body at `feet` out of the walls and ceilings of `hulls`.
    static void collide(std::span<const Hull> hulls, dvec3& feet, dvec3& along, f64& vertical);

    // Radius of the ground, and of the water over it (the same where dry), under `direction`.
    void ground(const dvec3& direction, f64& floor, f64& water) const;

    const PlanetSurface& m_surface;
    dvec3 m_feet{0.0}, m_previous{0.0}, m_velocity{0.0};
    dvec3 m_heading{0, 0, -1};
    f64 m_pitch = 0.0;
    bool m_grounded = true;
};

} // namespace exo::flight
