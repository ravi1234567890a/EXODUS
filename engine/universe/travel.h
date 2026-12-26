#pragma once
// The travel drive: carries a ship from above one body to above another.
//
// Speed is proportional to the distance from whichever end is nearer, so a trip to the moon and a trip across the
// system both take under a minute, and both start and end gently. The ship is measured from the nearer body, so the
// bodies' own motion, fast as the game's clock runs, never leaves it behind.
#include "universe/system.h"

namespace exo::universe {

struct DriveState {
    u32 from = 0, to = 0;
    u32 reference = 0; // `from`, then `to` once that is nearer
    dvec3 offset{0.0}; // metres from the reference body's middle, in system axes
    f64 speed = 0.0;   // m/s, of the last step
    bool arrived = false;
};

class TravelDrive {
public:
    static constexpr f64 kRate = 0.5;              // share of the distance to the nearer end covered each second
    static constexpr f64 kSlowest = 2000.0;        // m/s
    static constexpr f64 kArrivalHeight = 30000.0; // metres above the target's highest ground
    static constexpr f64 kClearance = 0.25;        // of a body's radius: how wide the drive goes around it

    // `system` must outlive the drive.
    explicit TravelDrive(const StarSystem& system) : m_system(system) {}

    // Sets off from `position`, metres from `from`'s middle in its surface frame. `from` and `to` must differ.
    void start(u32 from, u32 to, const dvec3& position, f64 seconds);
    // Flies for `dt` seconds of play. `seconds` is the star system's clock.
    void step(f64 dt, f64 seconds);

    [[nodiscard]] const DriveState& state() const { return m_state; }
    // Metres left to the point of arrival.
    [[nodiscard]] f64 remaining(f64 seconds) const;
    // Where the ship is, and which way it heads, in the surface frame of the body it is measured from.
    [[nodiscard]] dvec3 position(f64 seconds) const;
    [[nodiscard]] dvec3 heading(f64 seconds) const;

private:
    [[nodiscard]] dvec3 toTarget(f64 seconds) const; // from the ship to the target's middle, system axes
    [[nodiscard]] dvec3 direction(f64 seconds) const;
    [[nodiscard]] f64 arrivalRadius() const;

    const StarSystem& m_system;
    DriveState m_state;
};

} // namespace exo::universe
