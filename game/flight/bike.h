#pragma once
// The hover bike: rides a little above the ground of a planet, in its rotating surface frame. The handling is the
// hover speeder of the older simple-drive- project (docs/audit/simple-drive-audit.md, section 9) with its faults
// fixed: the lift only pushes, real speeds, fixed steps. No window, input device or GPU in here.
#include "flight/walker.h"

namespace exo::flight {

struct BikeInput {
    f64 throttle = 0; // -1..1; back brakes, then reverses
    f64 steer = 0;    // -1..1, right
    bool hop = false; // once per press
};

class Bike {
public:
    static constexpr f64 kRideHeight = 0.9; // metres from the ground to the model's origin
    static constexpr f64 kRadius = 0.8;     // for bumping into things
    static constexpr f64 kSpeed = 45.0, kReverseSpeed = 8.0; // m/s
    static constexpr f64 kSteepest = 1.2;   // rise over run that it can still ride up
    static constexpr f64 kShallows = 1.2;   // metres of water it can cross; skimming deeper water is a later upgrade

    // `surface` must outlive the bike.
    explicit Bike(const PlanetSurface& surface) : m_surface(surface) {}

    // Sets the bike at rest over the ground under `position`, pointing along `facing` (any vector not straight up).
    void place(const dvec3& position, const dvec3& facing);
    // One fixed step. An idle bike (nobody riding) is stepped with no input and comes to rest.
    void step(const BikeInput& input, std::span<const Obstacle> obstacles, f64 dt, std::span<const Hull> hulls = {});

    // The model's origin, between the two lift discs, `alpha` (0..1) of the way from the previous step to this one.
    [[nodiscard]] dvec3 position(f64 alpha = 1.0) const;
    // Model space to the surface frame: -Z forward, +Y up, leaning with the ground and the turn.
    [[nodiscard]] dquat orientation() const;
    [[nodiscard]] dvec3 facing() const { return m_heading; } // level
    [[nodiscard]] f64 speed() const;                         // m/s over the ground
    [[nodiscard]] bool grounded() const { return m_grounded; } // close enough to the ground to hop

private:
    struct Under {
        f64 radius; // of the ground, or of the water where that is higher
        f64 depth;  // of the water there, metres
    };
    [[nodiscard]] Under under(const dvec3& point) const;

    const PlanetSurface& m_surface;
    dvec3 m_position{0.0}, m_previous{0.0}, m_velocity{0.0};
    dvec3 m_heading{0, 0, -1};
    f64 m_steer = 0.0, m_pitch = 0.0, m_roll = 0.0;
    bool m_grounded = true;
};

} // namespace exo::flight
