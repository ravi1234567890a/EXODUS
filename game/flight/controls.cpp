#include "flight/controls.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace exo::flight {

namespace {
constexpr std::pair<const char*, const char*> kDefaults[] = {
    {"ship.throttle", "key:W, key:S*-1, axis:1*-1"},
    {"ship.stop", "key:X, pad:1"},
    {"ship.strafe", "key:D, key:A*-1, axis:0"},
    {"ship.lift", "key:Space, key:Left Ctrl*-1, axis:5, axis:4*-1"},
    {"ship.roll", "key:Q, key:E*-1, pad:9, pad:10*-1"},
    {"ship.pitch", "key:Down, key:Up*-1, axis:3"},
    {"ship.yaw", "key:Left, key:Right*-1, axis:2*-1"},
    {"ship.mouse_x", "mouse_x"},
    {"ship.mouse_y", "mouse_y"},
    {"ship.look", "mouse:3"},
    {"ship.boost", "key:Left Shift, pad:7"},
    {"ship.gear", "key:G, pad:2"},
    {"ship.assist", "key:Z, pad:3"},
    {"ship.camera", "key:C, pad:8"},
};
constexpr f64 kMouseStick = 0.006;  // stick travel per count
constexpr f64 kMouseLook = 0.0025;  // radians per count
constexpr f64 kThrottleRate = 0.6;  // full range per second
} // namespace

void FlightInput::bind(Input& input, const Config& settings) {
    Config defaults;
    for (const auto& [action, keys] : kDefaults) defaults.set(std::string("bindings.") + action, keys);
    input.loadBindings(defaults);
    input.loadBindings(settings);
}

FlightButtons FlightInput::update(const Input& input, f64 delta, bool mouseSteers) {
    const auto value = [&](const char* action) { return std::clamp<f64>(input.value(action), -1.0, 1.0); };
    const f64 before = m_controls.throttle;
    f64 throttle = before + value("ship.throttle") * kThrottleRate * delta;
    // The throttle catches at zero, so that slowing down never turns into reversing by accident.
    if (before > 0.0 && throttle < 0.0) throttle = 0.0;
    m_controls.throttle = input.down("ship.stop") || input.pressed("ship.stop") ? 0.0 : std::clamp(throttle, -0.25, 1.0);

    m_lookDelta = glm::dvec2(0.0);
    const glm::dvec2 mouse = mouseSteers ? glm::dvec2(input.value("ship.mouse_x"), input.value("ship.mouse_y"))
                                         : glm::dvec2(0.0);
    if (input.down("ship.look")) {
        m_lookDelta = -mouse * kMouseLook;
    } else {
        m_stick += mouse * kMouseStick;
    }
    m_stick *= std::exp(-4.0 * delta);
    m_stick = glm::clamp(m_stick, glm::dvec2(-1.0), glm::dvec2(1.0));

    m_controls.strafe = value("ship.strafe");
    m_controls.lift = value("ship.lift");
    m_controls.roll = value("ship.roll");
    m_controls.pitch = std::clamp(value("ship.pitch") - m_stick.y, -1.0, 1.0);
    m_controls.yaw = std::clamp(value("ship.yaw") - m_stick.x, -1.0, 1.0);
    m_controls.boost = input.down("ship.boost");

    return {input.pressed("ship.gear"), input.pressed("ship.assist"), input.pressed("ship.camera")};
}

} // namespace exo::flight
