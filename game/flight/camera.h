#pragma once
// Where the view sits while flying. Gives a position and orientation; the game hands them to the renderer.
#include "flight/ship.h"

namespace exo::flight {

enum class View : u8 { Chase, Cockpit };

struct CameraPose {
    dvec3 position{0.0}; // planet surface frame
    dquat orientation{1.0, 0.0, 0.0, 0.0};
};

class FlightCamera {
public:
    View view = View::Chase;
    void toggleView() { view = view == View::Chase ? View::Cockpit : View::Chase; }

    // `ship` is Ship::interpolated(). `look` is how far the player has turned their head this frame, radians
    // (x left, y up); the view drifts back once they stop.
    CameraPose update(const KinematicState& ship, const PlanetSurface& surface, f64 delta, glm::dvec2 look = glm::dvec2(0.0));
    // The next update() jumps straight to the ship, for teleports and boarding.
    void reset() { m_started = false; }

private:
    dquat m_follow{1.0, 0.0, 0.0, 0.0};
    glm::dvec2 m_look{0.0};
    f64 m_still = 0;
    bool m_started = false;
};

// The flattest dry spot within `radius` metres of `near`, or `near` itself when there is none.
[[nodiscard]] dvec3 parkingSpot(const PlanetSurface& surface, const dvec3& near, f64 radius = 400.0);

// Parks `ship` near `near`, looking further afield if the ground there is too steep. If it can rest nowhere, it is
// left hovering, which assistance holds while there is a pilot. Never fails.
void parkNear(Ship& ship, const PlanetSurface& surface, const dvec3& near);

} // namespace exo::flight
