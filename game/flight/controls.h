#pragma once
// Turns named input actions ("ship.*") into ShipControls. Gameplay uses "foot.*", and only one of the two reads.
#include "core/config.h"
#include "flight/ship.h"
#include "platform/input.h"

namespace exo::flight {

struct FlightButtons {
    bool gear = false, assist = false, camera = false; // pressed this frame
};

class FlightInput {
public:
    // Default keys and pad, then the player's own bindings from `settings` on top.
    static void bind(Input& input, const Config& settings);

    // Once per frame. The throttle stays where the pilot left it.
    // Without `mouseSteers` (the pointer is free for the menus) the mouse neither steers nor looks.
    FlightButtons update(const Input& input, f64 delta, bool mouseSteers = true);

    [[nodiscard]] const ShipControls& controls() const { return m_controls; }
    // After loading a save, so that a ship saved in flight keeps its throttle.
    void setThrottle(f64 throttle) { m_controls.throttle = throttle; }
    // Head turn for the camera this frame, radians; non-zero only while the look button is held.
    [[nodiscard]] glm::dvec2 look() const { return m_lookDelta; }
    void reset() { *this = {}; }

private:
    ShipControls m_controls;
    glm::dvec2 m_stick{0.0}; // the mouse as a joystick: -1..1, centring itself
    glm::dvec2 m_lookDelta{0.0};
};

} // namespace exo::flight
