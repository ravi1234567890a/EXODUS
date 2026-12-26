#include "hud.h"

#include "hud_math.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <imgui.h>

namespace exo::game {
namespace {

constexpr f64 kMessageSeconds = 9.0, kHelpSeconds = 20.0;
constexpr ImU32 kWhite = IM_COL32(236, 242, 246, 255), kDim = IM_COL32(176, 190, 200, 255),
                kAccent = IM_COL32(255, 184, 64, 255), kShip = IM_COL32(92, 214, 255, 255),
                kAlert = IM_COL32(255, 78, 64, 255), kPanel = IM_COL32(8, 14, 20, 150),
                kTrack = IM_COL32(255, 255, 255, 50);

// Sizes are given for a screen 1080 pixels high and grow with it.
struct Pen {
    ImDrawList& list;
    ImFont *text, *bold;
    float s;

    [[nodiscard]] ImVec2 measure(const std::string& t, float size, bool strong = false, float wrap = 0) const {
        ImFont* f = strong ? bold : text;
        return f->CalcTextSizeA(size * s, FLT_MAX, wrap * s, t.c_str());
    }
    // `align`: 0 left, 0.5 centred, 1 right of `at`. Returns the height used, in pixels.
    float write(ImVec2 at, const std::string& t, float size, ImU32 colour, bool strong = false, float align = 0,
                float wrap = 0, float alpha = 1) const {
        const ImVec2 box = measure(t, size, strong, wrap);
        const ImVec2 p(std::floor(at.x - box.x * align), std::floor(at.y));
        ImFont* f = strong ? bold : text;
        const auto faded = [alpha](ImU32 c) {
            const ImU32 a = static_cast<ImU32>(static_cast<float>(c >> IM_COL32_A_SHIFT) * alpha);
            return (c & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
        };
        // A dark edge keeps the words readable over bright sky and ground.
        list.AddText(f, size * s, {p.x + 1.5f * s, p.y + 1.5f * s}, faded(IM_COL32(0, 0, 0, 200)), t.c_str(), nullptr,
                     wrap * s);
        list.AddText(f, size * s, p, faded(colour), t.c_str(), nullptr, wrap * s);
        return box.y;
    }
    void panel(ImVec2 min, ImVec2 max, ImU32 edge) const {
        list.AddRectFilled(min, max, kPanel, 4 * s);
        list.AddRectFilled(min, {min.x + 3 * s, max.y}, edge);
    }
    void bar(ImVec2 at, float width, float height, f64 share, ImU32 colour) const {
        list.AddRectFilled(at, {at.x + width, at.y + height}, kTrack);
        list.AddRectFilled(at, {at.x + width * static_cast<float>(std::clamp(share, 0.0, 1.0)), at.y + height}, colour);
    }
};

f64 whole(f64 v) { return std::round(v) + 0.0; } // never "-0"

std::string distanceText(f64 metres) {
    metres = std::max(0.0, whole(metres));
    return metres < 1000.0 ? std::format("{:.0f} m", metres) : std::format("{:.1f} km", metres / 1000.0);
}

} // namespace

void Hud::loadFonts(const std::string& directory) {
    if (!ImGui::GetCurrentContext()) return;
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    atlas->AddFontDefault(); // stays the developer panels' font
    const auto load = [&](const char* name) -> ImFont* {
        const std::string path = directory + "/" + name;
        return std::filesystem::exists(path) ? atlas->AddFontFromFileTTF(path.c_str(), 24.0f) : nullptr;
    };
    m_text = load("Rajdhani-Medium.ttf");
    m_bold = load("Rajdhani-Bold.ttf");
}

void Hud::drawTravel(const std::string& destination, f64 metres) {
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    if (screen.x <= 0 || screen.y <= 0) return;
    ImFont* fallback = ImGui::GetFont();
    const Pen pen{*ImGui::GetBackgroundDrawList(), m_text ? m_text : fallback, m_bold ? m_bold : fallback,
                  screen.y / 1080.0f};
    const ImVec2 at(screen.x * 0.5f, screen.y * 0.82f);
    pen.write(at, "Travelling to " + destination, 34, kAccent, true, 0.5f);
    pen.write(ImVec2(at.x, at.y + 44 * pen.s), std::to_string(static_cast<i64>(metres / 1000.0)) + " km to go", 24,
              kShip, false, 0.5f);
}

void Hud::draw(const HudData& data, const render::Camera& camera, f64 delta) {
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    if (screen.x <= 0 || screen.y <= 0) return;
    ImFont* fallback = ImGui::GetFont();
    const Pen pen{*ImGui::GetBackgroundDrawList(), m_text ? m_text : fallback, m_bold ? m_bold : fallback,
                  screen.y / 1080.0f};
    const float s = pen.s, margin = 34 * s;
    const ShipReadout& ship = data.ship;
    const ImVec2 middle(screen.x * 0.5f, screen.y * 0.5f);

    // New messages start their own clock; the oldest ones leave.
    const u64 fresh = std::min<u64>(data.messageCount - std::min(m_seen, data.messageCount), data.messages.size());
    for (size_t i = data.messages.size() - fresh; i < data.messages.size(); ++i) m_messages.push_back({data.messages[i]});
    m_seen = data.messageCount;
    for (Message& m : m_messages) m.age += delta;
    std::erase_if(m_messages, [](const Message& m) { return m.age > kMessageSeconds; });
    if (m_messages.size() > 4) m_messages.erase(m_messages.begin(), m_messages.end() - 4);
    m_modeAge += delta;
    if (ship.onFoot != m_wasOnFoot || ship.riding != m_wasRiding)
        m_wasOnFoot = ship.onFoot, m_wasRiding = ship.riding, m_modeAge = 0;

    // Markers first, so that the readouts lie over them. Labels that would cover each other move down.
    std::vector<ImVec2> placed;
    for (const HudMarker& m : data.markers) {
        const ScreenPoint p = placeMarker(m.position, camera.position, camera.orientation, camera.verticalFov,
                                          screen.x, screen.y, 70 * s);
        ImVec2 at(static_cast<float>(p.x), static_cast<float>(p.y));
        // Kept clear of the two readouts at the top: a marker under one of them moves down, below it.
        if (at.x > screen.x - margin - 280 * s) at.y = std::max(at.y, m_rightBottom + 16 * s);
        if (at.x < margin + 530 * s) at.y = std::max(at.y, m_leftBottom + 16 * s);
        const ImU32 colour = m.ship ? kShip : kAccent;
        const float r = (p.inView ? 9 : 7) * s;
        const ImVec2 diamond[] = {{at.x, at.y - r}, {at.x + r, at.y}, {at.x, at.y + r}, {at.x - r, at.y}};
        if (p.inView)
            pen.list.AddPolyline(diamond, 4, colour, 2.5f * s, ImDrawFlags_Closed);
        else
            pen.list.AddConvexPolyFilled(diamond, 4, colour);
        ImVec2 label(at.x, at.y + 12 * s);
        const auto covers = [&](const ImVec2& o) {
            return std::abs(o.x - label.x) < 110 * s && std::abs(o.y - label.y) < 42 * s;
        };
        while (std::any_of(placed.begin(), placed.end(), covers)) label.y += 14 * s;
        placed.push_back(label);
        pen.write(label, m.name, 19, colour, true, 0.5f);
        pen.write({label.x, label.y + 19 * s}, distanceText(m.distance), 18, kWhite, false, 0.5f);
    }

    if (ship.onFoot && !ship.riding && !ship.freeCamera) {
        pen.list.AddCircleFilled(middle, 2.5f * s, kWhite);
        pen.list.AddCircle(middle, 3.5f * s, IM_COL32(0, 0, 0, 160));
    }

    // Objective, top left.
    m_leftBottom = 0;
    if (!data.objectives.empty()) {
        float y = margin;
        const float x = margin + 16 * s;
        const float wrap = 440;
        float height = 24 * s + pen.measure(data.objectives[0].first, 30, true, wrap).y +
                       pen.measure(data.objectives[0].second, 20, false, wrap).y;
        const auto line = [&](size_t i) { // jobs and contracts say what is left to do, objectives only their names
            const auto& [title, hint] = data.objectives[i];
            return title == "Job" || title == "Contract" ? title + ": " + hint : title;
        };
        for (size_t i = 1; i < std::min<size_t>(data.objectives.size(), 4); ++i)
            height += pen.measure(line(i), 20, false, wrap).y + 4 * s;
        pen.panel({margin, y - 10 * s}, {margin + (wrap + 32) * s, y + height + 10 * s}, kAccent);
        m_leftBottom = y + height + 10 * s;
        y += pen.write({x, y}, "OBJECTIVE", 17, kAccent, true) + 4 * s;
        y += pen.write({x, y}, data.objectives[0].first, 30, kWhite, true, 0, wrap) + 2 * s;
        y += pen.write({x, y}, data.objectives[0].second, 20, kDim, false, 0, wrap) + 6 * s;
        for (size_t i = 1; i < std::min<size_t>(data.objectives.size(), 4); ++i)
            y += pen.write({x, y}, line(i), 20, kDim, false, 0, wrap) + 4 * s;
    }

    // Wanted level, money, cargo and standing, top right.
    {
        const float x = screen.x - margin;
        float y = margin;
        if (data.heat > 0) {
            y += pen.write({x, y}, "WANTED", 30, kAlert, true, 1);
            const i64 levels = std::max<i64>(data.maxHeat, 1);
            for (i64 i = 0; i < levels; ++i) {
                const float left = x - static_cast<float>(levels - i) * 38 * s + 6 * s;
                pen.list.AddRectFilled({left, y + 2 * s}, {left + 32 * s, y + 10 * s},
                                       i < data.heat ? kAlert : kTrack);
            }
            y += 18 * s;
        }
        // Under the large "WANTED" only what to do about it is left to say.
        std::string wanted = data.wanted;
        if (const size_t colon = wanted.find(": "); data.heat > 0 && colon != std::string::npos) wanted.erase(0, colon + 2);
        if (!wanted.empty())
            y += pen.write({x, y}, wanted, 20, data.heat > 0 ? kWhite : kAccent, false, 1) + 10 * s;
        y += pen.write({x, y}, std::format("{} cr", data.credits), 28, kWhite, true, 1);
        if (data.debt > 0) y += pen.write({x, y}, std::format("debt {} cr", data.debt), 19, kDim, false, 1);
        y += pen.write({x, y}, std::format("cargo {} / {}", data.cargo, data.capacity), 19, kDim, false, 1);
        for (const std::string& item : data.cargoItems) y += pen.write({x, y}, item, 19, kWhite, false, 1);
        y += 10 * s;
        for (const std::string& line : data.standings) y += pen.write({x, y}, line, 18, kDim, false, 1);
        m_rightBottom = y;
    }

    // What has just happened, top centre, fading out.
    float y = margin;
    for (const Message& m : m_messages) {
        const float alpha = static_cast<float>(std::clamp(kMessageSeconds - m.age, 0.0, 1.0));
        y += pen.write({middle.x, y}, m.text, 22, kWhite, false, 0.5f, 620, alpha) + 6 * s;
    }

    // An offer to answer.
    if (!data.options.empty()) {
        const float wrap = 560;
        float height = pen.measure(data.offer, 24, true, wrap).y + 16 * s;
        height += static_cast<float>(data.options.size()) * 32 * s;
        const ImVec2 min(middle.x - (wrap / 2 + 20) * s, screen.y * 0.25f);
        pen.panel({min.x, min.y - 14 * s}, {middle.x + (wrap / 2 + 20) * s, min.y + height + 8 * s}, kAccent);
        float at = min.y;
        at += pen.write({middle.x, at}, data.offer, 24, kWhite, true, 0.5f, wrap) + 16 * s;
        for (size_t i = 0; i < data.options.size(); ++i, at += 32 * s)
            pen.write({middle.x, at}, std::format("[{}]  {}", i + 1, data.options[i]), 23, kAccent, false, 0.5f);
    }

    // What the factions offer, on the right: at the ship, or while wanted.
    if (!data.services.empty()) {
        const float x = screen.x - margin;
        float at = screen.y * 0.36f; // room for a full list above the controls
        at += pen.write({x, at}, data.servicesTitle, 18, kAccent, true, 1) + 4 * s;
        for (size_t i = 0; i < std::min<size_t>(data.services.size(), 9); ++i) {
            const auto& [text, refusal] = data.services[i];
            at += pen.write({x, at}, std::format("[{}]  {}", i + 1, text), 20, refusal.empty() ? kWhite : kDim, false, 1);
            if (!refusal.empty()) at += pen.write({x, at}, refusal, 17, kDim, false, 1);
            at += 6 * s;
        }
    }

    // Scanner and actions, below the middle.
    float low = screen.y * 0.68f;
    if (data.scanProgress > 0.0) {
        pen.write({middle.x, low}, "SCANNING", 18, kShip, true, 0.5f);
        pen.bar({middle.x - 130 * s, low + 24 * s}, 260 * s, 7 * s, data.scanProgress, kShip);
        low += 42 * s;
    }
    for (size_t from = 0; from < data.prompt.size();) {
        const size_t end = std::min(data.prompt.find('\n', from), data.prompt.size());
        low += pen.write({middle.x, low}, data.prompt.substr(from, end - from), 23, kWhite, false, 0.5f) + 4 * s;
        from = end + 1;
    }

    // Ship, bottom left.
    const float left = margin + 16 * s;
    if (ship.freeCamera) {
        pen.write({left, screen.y - margin - 30 * s}, "FREE CAMERA   F2 to return", 22, kShip, true);
    } else if (!ship.onFoot) {
        const float top = screen.y - margin - 190 * s;
        pen.panel({margin, top - 10 * s}, {margin + 330 * s, screen.y - margin}, kShip);
        pen.write({left, top}, std::format("{:.0f}", whole(ship.speed)), 52, kWhite, true);
        pen.write({left + 130 * s, top + 26 * s}, "m/s", 19, kDim);
        pen.write({left + 180 * s, top + 4 * s}, std::format("height {}", distanceText(ship.clearance)), 20, kWhite);
        pen.write({left + 180 * s, top + 28 * s}, std::format("climb {:+.0f}", whole(ship.climb)), 20, kDim);
        const auto gauge = [&](float at, const char* name, f64 share, ImU32 colour) {
            pen.write({left, at}, name, 18, kDim);
            pen.bar({left + 80 * s, at + 8 * s}, 210 * s, 7 * s, share, colour);
        };
        gauge(top + 62 * s, "THRUST", std::abs(ship.throttle), ship.throttle < 0 ? kAccent : kShip);
        gauge(top + 86 * s, "HULL", ship.hull, ship.hull < 0.35 ? kAlert : kWhite);
        pen.write({left, top + 112 * s}, ship.gearDown ? "GEAR DOWN" : "GEAR UP", 18,
                  ship.gearDown ? kWhite : kDim, true);
        pen.write({left + 110 * s, top + 112 * s}, ship.assist ? "ASSIST ON" : "ASSIST OFF", 18,
                  ship.assist ? kWhite : kAccent, true);
        const char* state = ship.destroyed ? "DESTROYED: a replacement is coming"
                            : ship.docked  ? "DOCKED"
                            : ship.landed  ? "LANDED"
                                           : "IN FLIGHT";
        pen.write({left, top + 140 * s}, state, 20, ship.destroyed ? kAlert : kShip, true);
        if (ship.canGetOut) pen.write({middle.x, screen.y * 0.82f}, "[B] get out", 23, kWhite, false, 0.5f);
        if (ship.tooSteep)
            pen.write({middle.x, screen.y * 0.82f}, "Too steep to land here: move to flatter ground", 23, kAccent,
                      true, 0.5f);
    } else if (ship.riding) {
        const float top = screen.y - margin - 70 * s;
        pen.panel({margin, top - 10 * s}, {margin + 230 * s, screen.y - margin}, kShip);
        pen.write({left, top}, std::format("{:.0f}", whole(ship.bikeSpeed)), 52, kWhite, true);
        pen.write({left + 130 * s, top + 26 * s}, "m/s", 19, kDim);
        if (ship.canGetOffBike) pen.write({middle.x, screen.y * 0.82f}, "[B] get off", 23, kWhite, false, 0.5f);
    } else if (ship.canRide) {
        pen.write({middle.x, screen.y * 0.82f}, "[B] ride the bike", 23, kWhite, false, 0.5f);
    } else if (ship.canGetIn) {
        pen.write({middle.x, screen.y * 0.82f}, "[B] get in", 23, kWhite, false, 0.5f);
    }

    // Controls, bottom right: for a while after getting in or out, or for as long as H says.
    if (!ship.freeCamera) {
        const float x = screen.x - margin;
        const float bottom = screen.y - margin;
        if (m_helpPinned || m_modeAge < kHelpSeconds) {
            static constexpr const char* kWalk[] = {"W A S D  walk    Shift  run    Space  jump",
                                                    "Click  look    Esc  free the mouse",
                                                    "F  scan    R  collect    V  use    T  repair",
                                                    "F6  save    F9  load    H  help"};
            static constexpr const char* kFly[] = {"Space / Ctrl  up, down    W S  thrust    X  stop",
                                                   "Click  steer    Q E  roll    A D  strafe    Shift  boost",
                                                   "G  gear    Z  assist    C  view    B  get out",
                                                   "J  travel drive    N  destination    V  dock",
                                                   "F6  save    F9  load    H  help"};
            static constexpr const char* kRide[] = {"W  go    S  brake, reverse    A D  steer",
                                                    "Space  hop",
                                                    "B  get off when slow",
                                                    "F6  save    F9  load    H  help"};
            const auto write = [&](const auto& lines) {
                float at = bottom - static_cast<float>(std::size(lines)) * 23 * s;
                for (const char* line : lines) {
                    pen.write({x, at}, line, 19, kDim, false, 1);
                    at += 23 * s;
                }
            };
            if (ship.riding)
                write(kRide);
            else if (ship.onFoot)
                write(kWalk);
            else
                write(kFly);
        } else {
            pen.write({x, bottom - 22 * s}, "H  controls", 18, kDim, false, 1);
        }
    }
}

} // namespace exo::game
