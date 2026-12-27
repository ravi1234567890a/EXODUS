#include "hud.h"

#include "hud_math.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <format>
#include <imgui.h>
#include <span>

namespace exo::game {
namespace {

constexpr f64 kMessageSeconds = 9.0, kHelpSeconds = 8.0;
// One ink, one accent and a red for trouble, flat.
constexpr ImU32 kWhite = IM_COL32(236, 233, 224, 255), kDim = IM_COL32(208, 204, 194, 255),
                kAccent = IM_COL32(226, 180, 98, 255), kAlert = IM_COL32(222, 88, 68, 255),
                kPlate = IM_COL32(16, 17, 18, 215), kRule = IM_COL32(236, 233, 224, 90),
                kTrack = IM_COL32(0, 0, 0, 150);

// Sizes are given for a screen 1920 by 1080 and grow with it (hudScale).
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
        // Words lie straight on the picture: a one-pixel dark edge keeps them readable over bright sky.
        const float edge = std::max(1.0f, s);
        for (const ImVec2 o : {ImVec2(-edge, 0), ImVec2(0, -edge), ImVec2(edge, edge), ImVec2(0, edge)})
            list.AddText(f, size * s, {p.x + o.x, p.y + o.y}, faded(IM_COL32(0, 0, 0, 165), alpha), t.c_str(), nullptr,
                         wrap * s);
        list.AddText(f, size * s, p, faded(colour, alpha), t.c_str(), nullptr, wrap * s);
        return box.y;
    }
    static ImU32 faded(ImU32 c, float alpha) {
        const ImU32 a = static_cast<ImU32>(static_cast<float>(c >> IM_COL32_A_SHIFT) * alpha);
        return (c & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
    }
    // Capitals set apart, for headings and instrument names.
    void spaced(ImVec2 at, std::string t, float size, ImU32 colour, float align = 0) const {
        for (char& c : t) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        const float gap = size * 0.14f * s;
        const auto each = [&](const auto& use) { // a character with whatever bytes continue it
            for (size_t i = 0, end = 0; i < t.size(); i = end) {
                for (end = i + 1; end < t.size() && (static_cast<unsigned char>(t[end]) & 0xC0) == 0x80;) ++end;
                use(t.substr(i, end - i));
            }
        };
        float width = -gap;
        each([&](const std::string& c) { width += measure(c, size, true).x + gap; });
        float x = at.x - width * align;
        each([&](const std::string& c) {
            write({x, at.y}, c, size, colour, true);
            x += measure(c, size, true).x + gap;
        });
    }
    // A thin line with the same dark edge as the words.
    void line(ImVec2 a, ImVec2 b, ImU32 colour, float thick = 1.5f) const {
        const float w = std::max(1.0f, thick * s);
        list.AddLine({a.x + 1, a.y + 1}, {b.x + 1, b.y + 1}, IM_COL32(0, 0, 0, 140), w);
        list.AddLine(a, b, colour, w);
    }
    // A flat dark backing with a fine outline, for the lists that are read and chosen from.
    void plate(const Box& box) const {
        const ImVec2 min(static_cast<float>(box.x0), static_cast<float>(box.y0));
        const ImVec2 max(static_cast<float>(box.x1), static_cast<float>(box.y1));
        list.AddRectFilled(min, max, kPlate);
        list.AddRect(min, max, kRule);
    }
    void rule(ImVec2 at, float width) const { list.AddLine(at, {at.x + width, at.y}, kRule, std::max(1.0f, s)); }
    void bar(ImVec2 at, float width, float height, f64 share, ImU32 colour) const {
        list.AddRectFilled(at, {at.x + width, at.y + height}, kTrack);
        list.AddRectFilled(at, {at.x + width * static_cast<float>(std::clamp(share, 0.0, 1.0)), at.y + height}, colour);
    }
};

// Lines of words one under another, measured before they are drawn so that a panel can go behind them.
struct Column {
    struct Line {
        std::string text;
        float size;
        ImU32 colour;
        bool strong;
        float gap; // above it
    };
    std::vector<Line> lines;

    void add(std::string text, float size, ImU32 colour, bool strong = false, float gap = 2) {
        lines.push_back({std::move(text), size, colour, strong, gap});
    }
    [[nodiscard]] ImVec2 measure(const Pen& pen, float wrap) const {
        ImVec2 all(0, 0);
        for (const Line& l : lines) {
            const ImVec2 box = pen.measure(l.text, l.size, l.strong, wrap);
            all.x = std::max(all.x, box.x);
            all.y += box.y + (&l == lines.data() ? 0 : l.gap * pen.s);
        }
        return all;
    }
    void write(const Pen& pen, ImVec2 at, float align, float wrap) const {
        for (const Line& l : lines) {
            if (&l != lines.data()) at.y += l.gap * pen.s;
            at.y += pen.write(at, l.text, l.size, l.colour, l.strong, align, wrap);
        }
    }
};

f64 whole(f64 v) { return std::round(v) + 0.0; } // never "-0"

std::string distanceText(f64 metres) {
    metres = std::max(0.0, whole(metres));
    return metres < 1000.0 ? std::format("{:.0f} m", metres) : std::format("{:.1f} km", metres / 1000.0);
}

// A scale that slides past a fixed reading, as on an aircraft's display. `side` is -1 for the one left of the
// middle, whose ticks and reading face left, and 1 for the right.
void tape(const Pen& pen, ImVec2 at, float side, f64 value, const char* name, const char* unit) {
    const float s = pen.s, half = 130 * s, step = 26 * s;
    const f64 each = tapeStep(value);
    pen.line({at.x, at.y - half}, {at.x, at.y + half}, kRule, 1);
    for (f64 n = std::max(0.0, std::ceil(value / each - 5)); n <= value / each + 5; ++n) {
        const float y = at.y - static_cast<float>(n - value / each) * step;
        if (std::abs(y - at.y) > half) continue;
        const bool major = std::fmod(n, 5.0) == 0.0;
        pen.line({at.x, y}, {at.x + side * (major ? 14 : 7) * s, y}, kWhite, 1);
        if (major && std::abs(y - at.y) > 30 * s)
            pen.write({at.x + side * 20 * s, y - 9 * s}, std::format("{:.0f}", n * each), 18, kDim, false,
                      side < 0 ? 1.0f : 0.0f);
    }
    // The reading: a box with its point on the scale.
    const std::string reading = std::format("{:.0f}", whole(value));
    const float wide = std::max(pen.measure(reading, 30, true).x + 18 * s, 76 * s), tall = 19 * s;
    const float near = at.x + side * 14 * s, far = near + side * wide;
    const ImVec2 box[] = {{at.x, at.y}, {near, at.y - tall}, {far, at.y - tall}, {far, at.y + tall}, {near, at.y + tall}};
    pen.list.AddConvexPolyFilled(box, 5, kPlate);
    pen.list.AddPolyline(box, 5, kWhite, std::max(1.0f, 1.5f * s), ImDrawFlags_Closed);
    pen.write({(near + far) / 2, at.y - 16 * s}, reading, 30, kWhite, true, 0.5f);
    pen.spaced({at.x, at.y - half - 28 * s}, name, 17, kAccent, 0.5f);
    pen.write({at.x, at.y + half + 6 * s}, unit, 18, kDim, false, 0.5f);
}

// A short upright gauge filled from the foot.
void gauge(const Pen& pen, ImVec2 foot, const char* name, f64 share, ImU32 colour) {
    const float s = pen.s, tall = 120 * s, half = 3.5f * s;
    const float level = foot.y - tall * static_cast<float>(std::clamp(share, 0.0, 1.0));
    pen.list.AddRectFilled({foot.x - half, foot.y - tall}, {foot.x + half, foot.y}, kTrack);
    pen.list.AddRectFilled({foot.x - half, level}, {foot.x + half, foot.y}, colour);
    pen.list.AddRect({foot.x - half, foot.y - tall}, {foot.x + half, foot.y}, kRule);
    pen.spaced({foot.x, foot.y + 6 * s}, name, 15, kDim, 0.5f);
}

// The compass strip across the top, with a tick for each marker's bearing. Returns its foot.
float headingTape(const Pen& pen, float middle, float top, f64 heading, std::span<const std::pair<f64, ImU32>> marks) {
    const float s = pen.s, half = 260 * s, degree = half / 45.0f, base = top + 30 * s;
    pen.line({middle - half, base}, {middle + half, base}, kRule, 1);
    for (int d = static_cast<int>(std::ceil((heading - 45.0) / 5.0)) * 5; d <= heading + 45.0; d += 5) {
        const float x = middle + static_cast<float>(d - heading) * degree;
        const int at = ((d % 360) + 360) % 360;
        pen.line({x, base}, {x, top + (at % 15 == 0 ? 20 : 25) * s}, kWhite, 1);
        if (at % 15 != 0 || std::abs(x - middle) < 40 * s) continue;
        static constexpr const char* kPoints[] = {"N", "E", "S", "W"};
        const std::string label = at % 90 == 0 ? std::string(kPoints[at / 90]) : std::format("{:03}", at);
        pen.write({x, top - 2 * s}, label, at % 90 == 0 ? 22.0f : 17.0f, at % 90 == 0 ? kWhite : kDim, true, 0.5f);
    }
    pen.write({middle, top - 6 * s}, std::format("{:03}", static_cast<int>(std::lround(heading)) % 360), 27, kWhite,
              true, 0.5f);
    pen.line({middle, base}, {middle - 6 * s, base + 10 * s}, kAccent);
    pen.line({middle, base}, {middle + 6 * s, base + 10 * s}, kAccent);
    for (const auto& [bearing, colour] : marks) {
        const f64 off = std::remainder(bearing - heading, 360.0);
        const float x = middle + static_cast<float>(std::clamp(off, -45.0, 45.0)) * degree;
        pen.list.AddRectFilled({x - 2 * s, base + 2 * s}, {x + 2 * s, base + 10 * s}, colour);
    }
    return base + 12 * s;
}

// The controls, two to a row.
struct Key {
    const char *key, *does;
};
constexpr Key kWalk[] = {{"W A S D", "walk"}, {"Shift", "run"},          {"Space", "jump"},   {"Click", "look"},
                         {"F", "scan"},       {"R", "collect"},          {"V", "use"},        {"T", "repair"},
                         {"B", "board"},      {"H", "hide controls"},    {"F6 / F9", "save / load"}, {"Esc", "menu"}};
constexpr Key kFly[] = {{"Space / Ctrl", "up / down"}, {"W S", "thrust"},        {"A D", "strafe"},
                        {"Q E", "roll"},               {"Click", "steer"},       {"Shift", "boost"},
                        {"X", "stop"},                 {"G", "landing gear"},    {"Z", "assist"},
                        {"C", "view"},                 {"J", "travel drive"},    {"N", "destination"},   {"V", "dock"},
                        {"B", "get out"},              {"H", "hide controls"},   {"F6 / F9", "save / load"},
                        {"Esc", "menu"}};
constexpr Key kRide[] = {{"W", "go"},           {"S", "brake, reverse"}, {"A D", "steer"},
                         {"Space", "hop"},      {"B", "get off"},        {"H", "hide controls"},
                         {"F6 / F9", "save / load"}, {"Esc", "menu"}};
// What shows by itself after getting in or out; H shows everything.
constexpr Key kFlyShort[] = {{"Space / Ctrl", "up / down"}, {"W S", "thrust"},     {"Click", "steer"},
                             {"B", "get out"},              {"H", "all controls"}, {"Esc", "menu"}};
constexpr Key kWalkShort[] = {{"W A S D", "walk"}, {"Click", "look"},     {"F", "scan"},
                              {"B", "board"},      {"H", "all controls"}, {"Esc", "menu"}};
constexpr Key kRideShort[] = {{"W S", "go, brake"}, {"A D", "steer"}, {"B", "get off"},
                              {"H", "all controls"}, {"Esc", "menu"}};
constexpr float kKeyRow = 23, kKeyColumn = 250, kKeyWidth = 112;

ImVec2 keysSize(const Pen& pen, std::span<const Key> keys) {
    return {2 * kKeyColumn * pen.s, static_cast<float>((keys.size() + 1) / 2) * kKeyRow * pen.s};
}

void writeKeys(const Pen& pen, ImVec2 at, std::span<const Key> keys) {
    for (size_t i = 0; i < keys.size(); ++i) {
        const float x = at.x + static_cast<float>(i % 2) * kKeyColumn * pen.s;
        const float y = at.y + static_cast<float>(i / 2) * kKeyRow * pen.s;
        pen.write({x, y}, keys[i].key, 19, kWhite, true);
        pen.write({x + kKeyWidth * pen.s, y}, keys[i].does, 19, kDim);
    }
}

// The heading a service is listed under.
std::string serviceGroup(const std::string& id) {
    if (id.starts_with("station:sell:")) return "Sell";
    if (id.starts_with("station:pay")) return "Debt";
    if (id.starts_with("station:yard") || id.starts_with("station:ship:")) return "Shipyard";
    if (id.starts_with("station:crew:")) return "Crew";
    if (id.starts_with("station:")) return "Contracts";
    if (id.starts_with("job:")) return "Jobs";
    return "Services";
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
                  static_cast<float>(hudScale(screen.x, screen.y))};
    const ImVec2 at(screen.x * 0.5f, screen.y * 0.82f);
    pen.write(at, "Travelling to " + destination, 34, kAccent, true, 0.5f);
    pen.write(ImVec2(at.x, at.y + 44 * pen.s), std::to_string(static_cast<i64>(metres / 1000.0)) + " km to go", 24,
              kWhite, false, 0.5f);
}

void Hud::draw(const HudData& data, const render::Camera& camera, f64 delta) {
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    if (screen.x <= 0 || screen.y <= 0) return;
    ImFont* fallback = ImGui::GetFont();
    ImDrawList& list = *ImGui::GetBackgroundDrawList();
    const Pen pen{list, m_text ? m_text : fallback, m_bold ? m_bold : fallback,
                  static_cast<float>(hudScale(screen.x, screen.y))};
    const float s = pen.s, margin = 30 * s, pad = 14 * s;
    const ShipReadout& ship = data.ship;
    const ImVec2 middle(screen.x * 0.5f, screen.y * 0.5f);

    // Radio lines are read one after another, each for as long as it takes to read.
    const u64 rung = std::min<u64>(data.callCount - std::min(m_callsSeen, data.callCount), data.calls.size());
    m_waiting.insert(m_waiting.end(), data.calls.end() - static_cast<std::ptrdiff_t>(rung), data.calls.end());
    m_callsSeen = data.callCount;
    if (!m_waiting.empty()) {
        m_callAge += delta;
        if (m_callAge > 4.0 + static_cast<f64>(m_waiting.front().second.size()) / 15.0)
            m_waiting.erase(m_waiting.begin()), m_callAge = 0.0;
    }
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

    // The readouts are drawn first, to know where they are, but lie over the markers.
    list.ChannelsSplit(2);
    list.ChannelsSetCurrent(1);
    std::vector<Box> taken; // what a marker must not cover
    const auto reserve = [&](ImVec2 min, ImVec2 max, bool plate = false) {
        const Box box{min.x, min.y, max.x, max.y};
        if (plate) pen.plate(box);
        taken.push_back(box);
    };

    // Objective, top left.
    float leftEdge = margin;
    if (!data.objectives.empty()) {
        const float wrap = 400;
        Column c;
        c.add(data.objectives[0].first, 30, kWhite, true);
        c.add(data.objectives[0].second, 21, kDim);
        for (size_t i = 1; i < std::min<size_t>(data.objectives.size(), 4); ++i) {
            // Jobs and contracts say what is left to do, other objectives only their names.
            const auto& [title, hint] = data.objectives[i];
            c.add(title == "Job" || title == "Contract" ? title + ": " + hint : title, 20, kWhite, false, 8);
        }
        const float head = 28 * s, height = head + c.measure(pen, wrap).y;
        leftEdge = margin + wrap * s + 2 * pad;
        reserve({margin, margin}, {leftEdge, margin + height});
        pen.spaced({margin + pad, margin}, "Objective", 17, kAccent);
        pen.line({margin, margin}, {margin, margin + height}, kAccent, 2);
        pen.line({margin, margin}, {margin + 8 * s, margin}, kAccent, 2);
        pen.line({margin, margin + height}, {margin + 8 * s, margin + height}, kAccent, 2);
        c.write(pen, {margin + pad, margin + head}, 0, wrap);
    }

    // Wanted level, money, cargo and standing, top right.
    float rightEdge = screen.x - margin, rightBottom = margin;
    {
        const float wrap = 320;
        Column c;
        const i64 levels = std::max<i64>(data.maxHeat, 1);
        // Under the large "WANTED" only what to do about it is left to say.
        std::string wanted = data.wanted;
        if (const size_t colon = wanted.find(": "); data.heat > 0 && colon != std::string::npos) wanted.erase(0, colon + 2);
        if (data.heat > 0) c.add("Wanted", 30, kAlert, true);
        const size_t barsAfter = c.lines.size();
        if (!wanted.empty()) c.add(wanted, 20, data.heat > 0 ? kWhite : kAccent, false, data.heat > 0 ? 20.0f : 2.0f);
        if (data.accounts) {
            c.add(std::format("{} cr", data.credits), 30, kWhite, true,
                  data.heat > 0 && wanted.empty() ? 20.0f : 8.0f);
            if (data.debt > 0) c.add(std::format("debt {} cr", data.debt), 20, kDim);
            c.add(std::format("cargo {} / {}", data.cargo, data.capacity), 20,
                  data.cargo >= data.capacity && data.capacity > 0 ? kAccent : kDim);
        }
        for (const std::string& item : data.cargoItems) c.add(item, 20, kWhite);
        float gap = 10;
        // Where the factions stand is for looking up, not for reading all the time: it comes with the full controls.
        if (m_helpPinned)
            for (const std::string& line : data.standings) c.add(line, 19, kDim, false, std::exchange(gap, 2.0f));
        const ImVec2 size = c.measure(pen, wrap);
        const float width = std::max(size.x, 150 * s);
        rightEdge = screen.x - margin - width - 2 * pad;
        rightBottom = c.lines.empty() ? margin : margin + size.y + 2 * pad;
        if (!c.lines.empty()) reserve({rightEdge, margin}, {screen.x - margin, rightBottom});
        const float x = screen.x - margin - pad;
        c.write(pen, {x, margin + pad}, 1, wrap);
        if (data.heat > 0 && barsAfter > 0) {
            const float y = margin + pad + pen.measure("Wanted", 30, true).y + 4 * s;
            for (i64 i = 0; i < levels; ++i) {
                const float left = x - static_cast<float>(levels - i) * 38 * s + 6 * s;
                list.AddRectFilled({left, y}, {left + 32 * s, y + 8 * s}, i < data.heat ? kAlert : kTrack);
            }
        }
    }

    // Which way the view looks, and where the marked places lie from here.
    const f64 heading = bearingDegrees(camera.position, camera.orientation * dvec3(0.0, 0.0, -1.0));
    std::vector<std::pair<f64, ImU32>> bearings;
    for (const HudMarker& m : data.markers)
        bearings.emplace_back(bearingDegrees(camera.position, m.position - camera.position), m.ship ? kWhite : kAccent);
    const float compassFoot = headingTape(pen, middle.x, margin, heading, bearings);
    reserve({middle.x - 270 * s, margin - 8 * s}, {middle.x + 270 * s, compassFoot});

    // What has just happened, under the compass, fading out.
    float top = compassFoot + 14 * s;
    {
        const float room = 2 * std::min(middle.x - leftEdge, rightEdge - middle.x) - 4 * pad;
        const float wrap = std::clamp(room / s, 260.0f, 640.0f);
        if (!m_waiting.empty()) {
            const auto& [speaker, words] = m_waiting.front();
            const float alpha = static_cast<float>(std::clamp(m_callAge * 4.0, 0.0, 1.0));
            const ImVec2 size = pen.measure(words, 24, false, wrap);
            const float wide = std::max(size.x, wrap * s * 0.5f), height = size.y + 34 * s;
            reserve({middle.x - wide / 2 - pad, top}, {middle.x + wide / 2 + pad, top + height});
            pen.spaced({middle.x, top + 4 * s}, speaker, 18, kAccent, 0.5f);
            pen.write({middle.x, top + 28 * s}, words, 24, kWhite, false, 0.5f, wrap, alpha);
            top += height + 16 * s;
        }
        for (const Message& m : m_messages) {
            const float alpha = static_cast<float>(std::clamp(kMessageSeconds - m.age, 0.0, 1.0));
            const ImVec2 size = pen.measure(m.text, 22, false, wrap);
            reserve({middle.x - size.x / 2 - pad, top}, {middle.x + size.x / 2 + pad, top + size.y + 10 * s});
            pen.write({middle.x, top + 5 * s}, m.text, 22, kWhite, false, 0.5f, wrap, alpha);
            top += size.y + 14 * s;
        }
    }

    // An offer to answer.
    if (!data.options.empty()) {
        const float wrap = 560;
        Column c;
        c.add(data.offer, 24, kWhite, true);
        for (size_t i = 0; i < data.options.size(); ++i)
            c.add(std::format("[{}]  {}", i + 1, data.options[i]), 23, kAccent, false, i == 0 ? 14.0f : 6.0f);
        const float height = c.measure(pen, wrap).y;
        const float at = std::max(screen.y * 0.24f, top + 8 * s);
        reserve({middle.x - wrap * s / 2 - pad, at}, {middle.x + wrap * s / 2 + pad, at + height + 2 * pad}, true);
        c.write(pen, {middle.x, at + pad}, 0.5f, wrap);
    }

    // The radio: what the station and the factions offer, on the right under the money.
    Box radio;
    if (!data.services.empty()) {
        constexpr float kBadge = 36, kWidest = 470;
        const std::string title = data.station.empty() ? data.servicesTitle : data.station;
        const size_t count = std::min<size_t>(data.services.size(), 9); // as many as there are number keys
        const std::string prefix = data.station + ": ";
        // Without what the headings already say: the station's name, and that a contract is one.
        const auto words = [&](const HudService& o) {
            std::string text = o.text;
            if (!data.station.empty() && text.starts_with(prefix)) text.erase(0, prefix.size());
            if (o.id.starts_with("station:take:") && text.starts_with("Contract: ")) text.erase(0, 10);
            if (!text.empty()) text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
            return text;
        };
        struct Row {
            std::string heading, text, refusal;
        };
        std::vector<Row> rows;
        float wide = pen.measure(title, 26, true).x / s, height = pen.measure(title, 26, true).y;
        std::string last;
        for (size_t i = 0; i < count; ++i) {
            const HudService& o = data.services[i];
            Row row{serviceGroup(o.id), words(o), o.refusal};
            // The way back from the shipyard closes its list; it does not start the heading again below the crew.
            const bool back = o.id == "station:yard" && !last.empty() && (last == "Crew" || last == "Shipyard");
            if (row.heading == last || back)
                row.heading.clear();
            else
                last = row.heading;
            wide = std::max(wide, kBadge + pen.measure(row.text, 20, false, kWidest - kBadge).x / s);
            if (!row.refusal.empty()) wide = std::max(wide, kBadge + pen.measure(row.refusal, 18).x / s);
            rows.push_back(std::move(row));
        }
        wide = std::min(wide + 1, kWidest);
        const float inner = wide - kBadge;
        for (const Row& row : rows) {
            if (!row.heading.empty()) height += pen.measure(row.heading, 19, true).y + 8 * s;
            height += std::max(pen.measure(row.text, 20, false, inner).y, 24 * s) + 5 * s;
            if (!row.refusal.empty()) height += pen.measure(row.refusal, 18, false, inner).y;
        }
        const float x = screen.x - margin - pad - wide * s;
        float y = std::max(screen.y * 0.24f, rightBottom + 12 * s);
        radio = {x - pad, y, screen.x - margin, y + height + 2 * pad};
        reserve({static_cast<float>(radio.x0), y}, {screen.x - margin, static_cast<float>(radio.y1)}, true);
        y += pad;
        pen.spaced({x, y}, title, 22, kWhite);
        y += pen.measure(title, 26, true).y;
        pen.rule({x, y + 3 * s}, wide * s);
        for (size_t i = 0; i < rows.size(); ++i) {
            const Row& row = rows[i];
            const bool open = row.refusal.empty();
            if (!row.heading.empty()) y += 8 * s, pen.spaced({x, y}, row.heading, 16, kAccent), y += pen.measure(row.heading, 19, true).y;
            y += 5 * s;
            list.AddRect({x, y + s}, {x + 24 * s, y + 25 * s}, open ? kWhite : kRule);
            pen.write({x + 12 * s, y + 2 * s}, std::to_string(i + 1), 20, open ? kWhite : kDim, true, 0.5f);
            const float used = pen.write({x + kBadge * s, y + 2 * s}, row.text, 20, open ? kWhite : kDim, false, 0, inner);
            y += std::max(used, 24 * s);
            if (!open) y += pen.write({x + kBadge * s, y}, row.refusal, 18, kDim, false, 0, inner);
        }
    }

    // The instruments, either side of the ship.
    const float level = screen.y * 0.54f;
    float out = std::min(430 * s, screen.x * 0.5f - 200 * s);
    // They draw in towards the middle rather than run under the radio's list.
    if (!data.services.empty())
        out = std::max(150 * s, std::min(out, static_cast<float>(radio.x0) - middle.x - 130 * s));
    const auto keep = [&](float x, float reach) { reserve({x - reach, level - 165 * s}, {x + reach, level + 215 * s}); };
    if (ship.freeCamera) {
        pen.spaced({margin, screen.y - margin - 24 * s}, "Free camera   F2 to return", 20, kWhite);
    } else if (!ship.onFoot) {
        const float left = middle.x - out, right = middle.x + out;
        // Docked, neither speed nor height changes, and the station's list reaches down over the height scale.
        const bool far = ship.clearance >= 10000.0;
        if (!ship.docked) {
            tape(pen, {left, level}, -1, ship.speed, "Speed", "m/s");
            tape(pen, {right, level}, 1, std::max(0.0, far ? ship.clearance / 1000.0 : ship.clearance), "Height",
                 far ? "km" : "m");
        }
        gauge(pen, {left + 34 * s, level + 130 * s}, "THR", std::abs(ship.throttle),
              ship.throttle < 0 ? kAccent : kWhite);
        gauge(pen, {right - 34 * s, level + 130 * s}, "HULL", ship.hull, ship.hull < 0.35 ? kAlert : kWhite);
        pen.write({right, level + 154 * s}, std::format("climb {:+.0f}", whole(ship.climb)), 18, kDim, false, 0.5f);
        pen.spaced({left, level + 164 * s}, ship.gearDown ? "Gear down" : "Gear up", 16,
                   ship.gearDown ? kWhite : kDim, 0.5f);
        pen.spaced({left, level + 186 * s}, ship.assist ? "Assist" : "Assist off", 16, ship.assist ? kWhite : kAccent,
                   0.5f);
        pen.spaced({right, level + 180 * s},
                   ship.destroyed ? "Destroyed" : ship.docked ? "Docked" : ship.landed ? "Landed" : "In flight", 18,
                   ship.destroyed ? kAlert : kAccent, 0.5f);
        keep(left - 30 * s, 100 * s);
        keep(right + 30 * s, 100 * s);
    } else if (ship.riding) {
        tape(pen, {middle.x - out, level}, -1, ship.bikeSpeed, "Speed", "m/s");
        keep(middle.x - out - 50 * s, 80 * s);
    }

    // Controls, bottom right: the few that matter for a while after getting in or out, all of them while H says so.
    if (!ship.freeCamera) {
        const bool all = m_helpPinned;
        const std::span<const Key> keys =
            ship.riding   ? (all ? std::span<const Key>(kRide) : std::span<const Key>(kRideShort))
            : ship.onFoot ? (all ? std::span<const Key>(kWalk) : std::span<const Key>(kWalkShort))
                          : (all ? std::span<const Key>(kFly) : std::span<const Key>(kFlyShort));
        const ImVec2 size = keysSize(pen, keys);
        const ImVec2 max(screen.x - margin, screen.y - margin);
        const ImVec2 min(max.x - size.x - 2 * pad, max.y - size.y - 2 * pad);
        const bool room = !radio.overlaps({min.x, min.y, max.x, max.y});
        if (room && (all || m_modeAge < kHelpSeconds)) {
            reserve(min, max, all);
            writeKeys(pen, {min.x + pad, min.y + pad}, keys);
        } else {
            const std::string hint = "H  controls    Esc  menu";
            const ImVec2 small = pen.measure(hint, 19);
            reserve({max.x - small.x - pad, max.y - small.y}, max);
            pen.write({max.x, max.y - small.y}, hint, 19, kDim, false, 1);
        }
    }

    // Scanner and what the buttons would do, together above the bottom of the screen.
    {
        Column c;
        if (data.scanProgress > 0.0) c.add("Scanning", 19, kAccent, true);
        const size_t barRow = c.lines.size();
        for (size_t from = 0; from < data.prompt.size();) {
            const size_t end = std::min(data.prompt.find('\n', from), data.prompt.size());
            c.add(data.prompt.substr(from, end - from), 23, kWhite, false,
                  c.lines.size() == barRow && barRow ? 20.0f : 4.0f);
            from = end + 1;
        }
        if (!ship.freeCamera) {
            if (ship.riding) {
                if (ship.canGetOffBike) c.add("[B] get off", 23, kWhite);
            } else if (!ship.onFoot) {
                if (ship.canGetOut) c.add("[B] get out", 23, kWhite);
                if (ship.tooSteep) c.add("Too steep to land here: move to flatter ground", 23, kAccent, true);
            } else if (ship.canRide) {
                c.add("[B] ride the bike", 23, kWhite);
            } else if (ship.canGetIn) {
                c.add("[B] get in", 23, kWhite);
            }
        }
        if (!c.lines.empty()) {
            const float wrap = 620;
            const ImVec2 size = c.measure(pen, wrap);
            const bool scanning = data.scanProgress > 0.0;
            const float extra = scanning && c.lines.size() == barRow ? 16 * s : 0;
            const float width = std::max(size.x, scanning ? 260 * s : 0.0f);
            const float bottom = screen.y * 0.86f;
            const float y = bottom - size.y - extra - 2 * pad;
            reserve({middle.x - width / 2 - pad, y}, {middle.x + width / 2 + pad, bottom});
            c.write(pen, {middle.x, y + pad}, 0.5f, wrap);
            if (scanning)
                pen.bar({middle.x - 130 * s, y + pad + pen.measure("Scanning", 19, true).y + 6 * s}, 260 * s, 7 * s,
                        data.scanProgress, kAccent);
        }
    }

    if (ship.onFoot && !ship.riding && !ship.freeCamera) {
        list.AddCircleFilled(middle, 2.5f * s, kWhite);
        list.AddCircle(middle, 3.5f * s, IM_COL32(0, 0, 0, 160));
    }

    // Markers, under the readouts and clear of them and of each other.
    list.ChannelsSetCurrent(0);
    std::vector<Box> marks = taken;
    for (const HudMarker& m : data.markers) {
        const ScreenPoint p = placeMarker(m.position, camera.position, camera.orientation, camera.verticalFov,
                                          screen.x, screen.y, 70 * s);
        const std::string distance = distanceText(m.distance);
        const float width = std::max(pen.measure(m.name, 17, true).x * 1.3f, pen.measure(distance, 19).x) + 6 * s;
        // The diamond and the words under it move as one, so that neither is left under a readout or on another.
        const Box box = placeBox(p.x, p.y - 10 * s, width, 62 * s, screen.x, screen.y, marks);
        marks.push_back(box);
        const float x = static_cast<float>(box.x0 + box.x1) / 2, head = static_cast<float>(box.y0);
        const ImVec2 at(x, head + 10 * s);
        const ImU32 colour = m.ship ? kWhite : kAccent;
        const float r = (p.inView ? 9 : 7) * s;
        const ImVec2 corners[] = {{at.x, at.y - r}, {at.x + r, at.y}, {at.x, at.y + r}, {at.x - r, at.y}};
        for (int i = 0; i < 4; ++i) pen.line(corners[i], corners[(i + 1) % 4], colour);
        if (!p.inView) list.AddCircleFilled(at, 2 * s, colour);
        pen.spaced({x, head + 21 * s}, m.name, 17, colour, 0.5f);
        pen.write({x, head + 41 * s}, distance, 19, kWhite, false, 0.5f);
        // A marker in view that had to move points back at its place.
        if (p.inView && std::abs(head - (p.y - 10 * s)) > 20 * s) {
            const bool down = head > p.y;
            list.AddLine({static_cast<float>(p.x), static_cast<float>(p.y)}, {x, down ? at.y - r : head + 62 * s},
                         Pen::faded(colour, 0.6f), 1.5f * s);
        }
    }
    list.ChannelsMerge();
}

void Hud::drawMenu(const PauseMenu& menu, const std::vector<std::pair<std::string, std::string>>& log) {
    m_menuEntries.clear();
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    if (screen.x <= 0 || screen.y <= 0) return;
    ImFont* fallback = ImGui::GetFont();
    ImDrawList& list = *ImGui::GetForegroundDrawList();
    const Pen pen{list, m_text ? m_text : fallback, m_bold ? m_bold : fallback,
                  static_cast<float>(hudScale(screen.x, screen.y))};
    const float s = pen.s;
    const ImVec2 middle(screen.x * 0.5f, screen.y * 0.5f);
    const PauseMenu::Page page = menu.page();
    // The title screen lets more of the world through than a pause does.
    if (!menu.title()) list.AddRectFilled({0, 0}, screen, IM_COL32(0, 0, 0, 110));
    const float left = 96 * s;
    const float wide = page == PauseMenu::Page::Controls ? 2 * kKeyColumn
                       : page == PauseMenu::Page::Log    ? 620.0f
                                                         : 420.0f;
    const float band = left + wide * s + 56 * s;
    list.AddRectFilled({0, 0}, {band, screen.y}, IM_COL32(12, 13, 14, menu.title() ? 225 : 242));
    list.AddLine({band, 0}, {band, screen.y}, kRule, std::max(1.0f, s));
    const auto marker = [&](float y) {
        const float at = y + 17 * s;
        pen.line({left - 28 * s, at - 7 * s}, {left - 16 * s, at}, kAccent, 2);
        pen.line({left - 16 * s, at}, {left - 28 * s, at + 7 * s}, kAccent, 2);
    };

    if (page == PauseMenu::Page::Controls) {
        const std::pair<const char*, std::span<const Key>> pages[] = {
            {"In the ship", kFly}, {"On foot", kWalk}, {"On the hover bike", kRide}};
        float height = 40 * s;
        for (const auto& [name, keys] : pages) height += 38 * s + keysSize(pen, keys).y;
        float y = std::max(middle.y - height / 2, 4 * s);
        for (const auto& [name, keys] : pages) {
            pen.spaced({left, y}, name, 19, kAccent);
            y += 28 * s;
            writeKeys(pen, {left, y}, keys);
            y += keysSize(pen, keys).y + 10 * s;
        }
        pen.write({left, y + 8 * s}, "Esc or Enter to go back", 19, kDim);
        return;
    }
    if (page == PauseMenu::Page::Log) {
        // The latest lines that fit, oldest at the top.
        const float room = screen.y - 250 * s;
        size_t first = log.size();
        for (float used = 0; first > 0; --first) {
            used += pen.measure(log[first - 1].second, 22, false, wide).y + 40 * s;
            if (used > room) break;
        }
        pen.spaced({left, 70 * s}, "Radio log", 34, kWhite);
        pen.rule({left, 118 * s}, wide * s);
        float y = 138 * s;
        if (log.empty()) pen.write({left, y}, "Nobody has called yet", 22, kDim);
        for (size_t i = first; i < log.size(); ++i) {
            pen.spaced({left, y}, log[i].first, 17, kAccent);
            y += 22 * s;
            y += pen.write({left, y}, log[i].second, 22, kWhite, false, 0, wide) + 18 * s;
        }
        pen.write({left, screen.y - 70 * s}, "Esc or Enter to go back", 19, kDim);
        return;
    }

    constexpr float kRow = 48;
    float y = screen.y * 0.22f;
    pen.spaced({left, y}, "Exodus", menu.title() ? 72.0f : 56.0f, kWhite);
    const char* under = page == PauseMenu::Page::Settings  ? "Settings"
                        : page == PauseMenu::Page::Confirm ? "Start again? The saved game will be replaced"
                        : menu.title()                     ? "Rise through the underworld"
                                                           : "Paused";
    pen.spaced({left, y + 80 * s}, under, 18, kAccent);
    pen.rule({left, y + 112 * s}, 420 * s);
    y += 138 * s;
    if (page == PauseMenu::Page::Settings) {
        const Options& o = menu.options;
        const std::pair<const char*, std::string> rows[] = {
            {"Volume", std::format("{:.0f}%", 100 * o.volume)},
            {"Mouse speed", std::format("{:.2f}", o.mouseSpeed)},
            {"Field of view", std::format("{:.0f}", o.fieldOfView)},
            {"Invert look", o.invertLook ? "On" : "Off"},
            {"Camera motion", std::format("{:.0f}%", 100 * o.cameraMotion)},
            {"Music", std::format("{:.0f}%", 100 * o.music)}};
        for (size_t i = 0; i < std::size(rows); ++i, y += kRow * s) {
            const bool chosen = i == menu.selected();
            if (chosen) marker(y);
            pen.spaced({left, y + 4 * s}, rows[i].first, 26, chosen ? kAccent : kWhite);
            pen.write({left + 420 * s, y + 4 * s}, rows[i].second, 26, chosen ? kAccent : kWhite, true, 1);
            m_menuEntries.push_back({left - 30 * s, y, left + 420 * s, y + kRow * s});
        }
        pen.write({left, y + 16 * s}, "Left and right to change, Esc to go back", 19, kDim);
        return;
    }
    const std::span<const MenuEntry> entries = menu.entries();
    for (size_t i = 0; i < entries.size(); ++i, y += kRow * s) {
        const bool chosen = i == menu.selected();
        if (chosen) marker(y);
        pen.spaced({left, y + 4 * s}, entries[i].label, 26, chosen ? kAccent : kWhite);
        m_menuEntries.push_back({left - 30 * s, y, left + 420 * s, y + kRow * s});
    }
    if (!menu.title())
        pen.write({left, screen.y - 70 * s}, "The game saves by itself every few minutes and when you quit", 18, kDim);
}

std::optional<size_t> Hud::menuEntryAt(f64 x, f64 y) const {
    for (size_t i = 0; i < m_menuEntries.size(); ++i)
        if (const Box& b = m_menuEntries[i]; x >= b.x0 && x < b.x1 && y >= b.y0 && y < b.y1) return i;
    return std::nullopt;
}

} // namespace exo::game
