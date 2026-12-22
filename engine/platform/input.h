#pragma once
// Raw device state plus named actions, so gameplay code never mentions a key.
#include "core/types.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace exo {

class Config;

class Input {
public:
    static constexpr u32 kKeys = 512; // SDL scancodes
    static constexpr u32 kMouseButtons = 6;
    static constexpr u32 kPadButtons = 32;
    static constexpr u32 kPadAxes = 8;

    // --- actions ---
    // Binding text: "key:W", "mouse:1", "pad:0", "mouse_x", "mouse_y", "wheel", "axis:2", with an optional scale
    // after '*' ("key:S*-1"). An action may have several bindings; their values add up.
    bool bind(const std::string& action, const std::string& binding);
    void loadBindings(const Config& config); // [bindings] action = key:W, axis:1*-1

    [[nodiscard]] f32 value(const std::string& action) const; // analogue; buttons count as 0 or 1
    [[nodiscard]] bool down(const std::string& action) const;
    [[nodiscard]] bool pressed(const std::string& action) const; // went down this frame

    // --- filled in by the platform layer, or by tests ---
    void beginFrame();
    void setKey(u32 scancode, bool isDown);
    void setMouseButton(u32 button, bool isDown);
    void addMouseMotion(vec2 delta) { m_mouseDelta += delta; }
    void addWheel(f32 delta) { m_wheel += delta; }
    void setPadButton(u32 button, bool isDown);
    void setPadAxis(u32 axis, f32 v);
    void releaseAll(); // focus lost: no key may stay stuck

    // The debug UI claims input while it has focus. Actions named "debug.*" still work, or F1 could not hide it.
    void setSuppressed(bool suppressed) { m_suppressed = suppressed; }

private:
    enum class Source : u8 { Key, Mouse, Pad, PadAxis, MouseX, MouseY, Wheel };
    struct Binding {
        Source source;
        u32 code;
        f32 scale;
    };
    struct Button {
        bool down = false, pressed = false;
    };
    [[nodiscard]] static bool parse(const std::string& text, Binding& out);
    [[nodiscard]] bool suppressed(const std::string& action) const {
        return m_suppressed && !action.starts_with("debug.");
    }
    [[nodiscard]] f32 read(const Binding& b) const;
    static void setButton(Button& b, bool isDown);

    std::unordered_map<std::string, std::vector<Binding>> m_actions;
    Button m_keys[kKeys];
    Button m_mouse[kMouseButtons];
    Button m_pad[kPadButtons];
    f32 m_axes[kPadAxes] = {};
    vec2 m_mouseDelta{0.0f};
    f32 m_wheel = 0.0f;
    bool m_suppressed = false;
};

} // namespace exo
