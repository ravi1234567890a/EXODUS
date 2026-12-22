#include "platform/input.h"

#include "core/config.h"

#include <SDL3/SDL_keyboard.h>

#include <algorithm>
#include <charconv>
#include <cmath>

namespace exo {
namespace {
constexpr f32 kDeadZone = 0.12f;

bool parseCode(std::string_view text, u32 limit, u32& out) {
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), out);
    return ec == std::errc{} && end == text.data() + text.size() && out < limit;
}
} // namespace

bool Input::parse(const std::string& text, Binding& out) {
    std::string name = text;
    out.scale = 1.0f;
    if (const auto star = text.find('*'); star != std::string::npos) {
        // Through Config for a locale-independent parse.
        Config c;
        c.set("scale", text.substr(star + 1));
        out.scale = static_cast<f32>(c.getFloat("scale", 1.0));
        name = text.substr(0, star);
    }
    out.code = 0;
    if (name == "mouse_x") return out.source = Source::MouseX, true;
    if (name == "mouse_y") return out.source = Source::MouseY, true;
    if (name == "wheel") return out.source = Source::Wheel, true;
    const auto colon = name.find(':');
    if (colon == std::string::npos) return false;
    const std::string kind = name.substr(0, colon), code = name.substr(colon + 1);
    if (kind == "key") {
        out.source = Source::Key;
        out.code = static_cast<u32>(SDL_GetScancodeFromName(code.c_str()));
        return out.code != 0 && out.code < kKeys;
    }
    if (kind == "mouse") return out.source = Source::Mouse, parseCode(code, kMouseButtons, out.code);
    if (kind == "pad") return out.source = Source::Pad, parseCode(code, kPadButtons, out.code);
    if (kind == "axis") return out.source = Source::PadAxis, parseCode(code, kPadAxes, out.code);
    return false;
}

bool Input::bind(const std::string& action, const std::string& binding) {
    Binding b{};
    if (!parse(binding, b)) {
        LOG_WARN("input", "bad binding '{}' for '{}'", binding, action);
        return false;
    }
    m_actions[action].push_back(b);
    return true;
}

void Input::loadBindings(const Config& config) {
    for (const auto& [key, value] : config.values()) {
        if (!key.starts_with("bindings.")) continue;
        const std::string action = key.substr(9);
        m_actions[action].clear(); // a configured action replaces its defaults
        for (size_t start = 0; start <= value.size();) {
            const size_t comma = std::min(value.find(',', start), value.size());
            std::string item = value.substr(start, comma - start);
            item.erase(0, item.find_first_not_of(" "));
            item.erase(item.find_last_not_of(" ") + 1); // key names such as "Left Shift" contain spaces
            if (!item.empty()) bind(action, item);
            start = comma + 1;
        }
    }
}

f32 Input::read(const Binding& b) const {
    switch (b.source) {
    case Source::Key: return m_keys[b.code].down ? b.scale : 0.0f;
    case Source::Mouse: return m_mouse[b.code].down ? b.scale : 0.0f;
    case Source::Pad: return m_pad[b.code].down ? b.scale : 0.0f;
    case Source::PadAxis: return m_axes[b.code] * b.scale;
    case Source::MouseX: return m_mouseDelta.x * b.scale;
    case Source::MouseY: return m_mouseDelta.y * b.scale;
    case Source::Wheel: return m_wheel * b.scale;
    }
    return 0.0f;
}

f32 Input::value(const std::string& action) const {
    const auto it = m_actions.find(action);
    if (it == m_actions.end() || suppressed(action)) return 0.0f;
    f32 sum = 0.0f;
    for (const Binding& b : it->second) sum += read(b);
    return sum;
}

bool Input::down(const std::string& action) const { return std::abs(value(action)) > 0.5f; }

bool Input::pressed(const std::string& action) const {
    const auto it = m_actions.find(action);
    if (it == m_actions.end() || suppressed(action)) return false;
    return std::any_of(it->second.begin(), it->second.end(), [this](const Binding& b) {
        switch (b.source) {
        case Source::Key: return m_keys[b.code].pressed;
        case Source::Mouse: return m_mouse[b.code].pressed;
        case Source::Pad: return m_pad[b.code].pressed;
        default: return false;
        }
    });
}

void Input::setButton(Button& b, bool isDown) {
    b.pressed = b.pressed || (isDown && !b.down); // survives a press and release within one frame
    b.down = isDown;
}
void Input::setKey(u32 c, bool isDown) {
    if (c < kKeys) setButton(m_keys[c], isDown);
}
void Input::setMouseButton(u32 b, bool isDown) {
    if (b < kMouseButtons) setButton(m_mouse[b], isDown);
}
void Input::setPadButton(u32 b, bool isDown) {
    if (b < kPadButtons) setButton(m_pad[b], isDown);
}
void Input::setPadAxis(u32 axis, f32 v) {
    if (axis >= kPadAxes) return;
    const f32 magnitude = std::abs(v);
    m_axes[axis] = magnitude < kDeadZone ? 0.0f : std::copysign((magnitude - kDeadZone) / (1.0f - kDeadZone), v);
}

void Input::beginFrame() {
    for (auto& b : m_keys) b.pressed = false;
    for (auto& b : m_mouse) b.pressed = false;
    for (auto& b : m_pad) b.pressed = false;
    m_mouseDelta = vec2(0.0f);
    m_wheel = 0.0f;
}

void Input::releaseAll() {
    for (auto& b : m_keys) b = {};
    for (auto& b : m_mouse) b = {};
    for (auto& b : m_pad) b = {};
    std::fill(std::begin(m_axes), std::end(m_axes), 0.0f);
}

} // namespace exo
