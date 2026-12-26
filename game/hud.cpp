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

constexpr f64 kMessageSeconds = 9.0, kHelpSeconds = 20.0;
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
        // Most words lie straight on the picture: a thin dark outline keeps them readable over bright sky.
        const float edge = std::max(1.0f, 1.2f * s);
        for (const ImVec2 o : {ImVec2(-edge, 0), ImVec2(edge, 0), ImVec2(0, -edge), ImVec2(0, edge), ImVec2(edge, edge)})
            list.AddText(f, size * s, {p.x + o.x, p.y + o.y}, faded(IM_COL32(0, 0, 0, 205), alpha), t.c_str(), nullptr,
                         wrap * s);
        list.AddText(f, size * s, p, faded(colour, alpha), t.c_str(), nullptr, wrap * s);
        return box.y;
    }
    static ImU32 faded(ImU32 c, float alpha) {
        const ImU32 a = static_cast<ImU32>(static_cast<float>(c >> IM_COL32_A_SHIFT) * alpha);
        return (c & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
    }
    // A plain backing, for the lists that are read and chosen from.
    void plate(const Box& box) const {
        list.AddRectFilled({static_cast<float>(box.x0), static_cast<float>(box.y0)},
                           {static_cast<float>(box.x1), static_cast<float>(box.y1)}, kPlate);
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
constexpr float kKeyRow = 23, kKeyColumn = 250, kKeyWidth = 104;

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
        const float wrap = 420;
        Column c;
        c.add("Objective", 19, kAccent, true);
        c.add(data.objectives[0].first, 30, kWhite, true, 10);
        c.add(data.objectives[0].second, 21, kDim);
        for (size_t i = 1; i < std::min<size_t>(data.objectives.size(), 4); ++i) {
            // Jobs and contracts say what is left to do, other objectives only their names.
            const auto& [title, hint] = data.objectives[i];
            c.add(title == "Job" || title == "Contract" ? title + ": " + hint : title, 20, kWhite, false, 8);
        }
        const float height = c.measure(pen, wrap).y;
        leftEdge = margin + wrap * s + 2 * pad;
        reserve({margin, margin}, {leftEdge, margin + height + 2 * pad});
        c.write(pen, {margin + pad, margin + pad}, 0, wrap);
        pen.rule({margin + pad, margin + pad + pen.measure("Objective", 19, true).y + 4 * s}, 150 * s);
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
        c.add(std::format("{} cr", data.credits), 30, kWhite, true, data.heat > 0 && wanted.empty() ? 20.0f : 8.0f);
        if (data.debt > 0) c.add(std::format("debt {} cr", data.debt), 20, kDim);
        c.add(std::format("cargo {} / {}", data.cargo, data.capacity), 20,
              data.cargo >= data.capacity && data.capacity > 0 ? kAccent : kDim);
        for (const std::string& item : data.cargoItems) c.add(item, 20, kWhite);
        float gap = 10;
        for (const std::string& line : data.standings) c.add(line, 19, kDim, false, std::exchange(gap, 2.0f));
        const ImVec2 size = c.measure(pen, wrap);
        const float width = std::max(size.x, 150 * s);
        rightEdge = screen.x - margin - width - 2 * pad;
        rightBottom = margin + size.y + 2 * pad;
        reserve({rightEdge, margin}, {screen.x - margin, rightBottom});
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

    // What has just happened, top centre between the two readouts, fading out.
    float top = margin;
    {
        const float room = 2 * std::min(middle.x - leftEdge, rightEdge - middle.x) - 4 * pad;
        const float wrap = std::clamp(room / s, 260.0f, 640.0f);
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
            if (row.heading == last)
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
        y += pen.write({x, y}, title, 26, kWhite, true);
        pen.rule({x, y + 3 * s}, wide * s);
        for (size_t i = 0; i < rows.size(); ++i) {
            const Row& row = rows[i];
            const bool open = row.refusal.empty();
            if (!row.heading.empty()) y += 8 * s, y += pen.write({x, y}, row.heading, 19, kAccent, true);
            y += 5 * s;
            pen.write({x + 4 * s, y + 2 * s}, std::to_string(i + 1), 20, open ? kAccent : kDim, true);
            const float used = pen.write({x + kBadge * s, y + 2 * s}, row.text, 20, open ? kWhite : kDim, false, 0, inner);
            y += std::max(used, 24 * s);
            if (!open) y += pen.write({x + kBadge * s, y}, row.refusal, 18, kDim, false, 0, inner);
        }
    }

    // Ship or bike readout, bottom left.
    if (ship.freeCamera) {
        const std::string words = "Free camera   F2 to return";
        const ImVec2 size = pen.measure(words, 22, true);
        const float y = screen.y - margin - size.y - 2 * pad;
        reserve({margin, y}, {margin + size.x + 2 * pad, screen.y - margin});
        pen.write({margin + pad, y + pad}, words, 22, kWhite, true);
    } else if (!ship.onFoot) {
        const float left = margin + pad;
        const float y = screen.y - margin - 190 * s;
        reserve({margin, y - 10 * s}, {margin + 340 * s, screen.y - margin});
        pen.write({left, y}, std::format("{:.0f}", whole(ship.speed)), 52, kWhite, true);
        pen.write({left + 130 * s, y + 26 * s}, "m/s", 20, kDim);
        pen.write({left + 180 * s, y + 4 * s}, std::format("height {}", distanceText(ship.clearance)), 21, kWhite);
        pen.write({left + 180 * s, y + 28 * s}, std::format("climb {:+.0f}", whole(ship.climb)), 21, kDim);
        const auto gauge = [&](float at, const char* name, f64 share, ImU32 colour) {
            pen.write({left, at}, name, 19, kDim);
            pen.bar({left + 80 * s, at + 8 * s}, 220 * s, 7 * s, share, colour);
        };
        gauge(y + 62 * s, "Thrust", std::abs(ship.throttle), ship.throttle < 0 ? kAccent : kWhite);
        gauge(y + 86 * s, "Hull", ship.hull, ship.hull < 0.35 ? kAlert : kWhite);
        pen.write({left, y + 112 * s}, ship.gearDown ? "Gear down" : "Gear up", 19, ship.gearDown ? kWhite : kDim,
                  true);
        pen.write({left + 115 * s, y + 112 * s}, ship.assist ? "Assist on" : "Assist off", 19,
                  ship.assist ? kWhite : kAccent, true);
        const char* state = ship.destroyed ? "Destroyed: a replacement is coming"
                            : ship.docked  ? "Docked"
                            : ship.landed  ? "Landed"
                                           : "In flight";
        pen.write({left, y + 140 * s}, state, 20, ship.destroyed ? kAlert : kAccent, true);
    } else if (ship.riding) {
        const float left = margin + pad;
        const float y = screen.y - margin - 70 * s;
        reserve({margin, y - 10 * s}, {margin + 240 * s, screen.y - margin});
        pen.write({left, y}, std::format("{:.0f}", whole(ship.bikeSpeed)), 52, kWhite, true);
        pen.write({left + 130 * s, y + 26 * s}, "m/s", 20, kDim);
    }

    // Controls, bottom right: for a while after getting in or out, or for as long as H says.
    if (!ship.freeCamera) {
        const std::span<const Key> keys = ship.riding ? std::span<const Key>(kRide)
                                          : ship.onFoot ? std::span<const Key>(kWalk)
                                                        : std::span<const Key>(kFly);
        const ImVec2 size = keysSize(pen, keys);
        const ImVec2 max(screen.x - margin, screen.y - margin);
        const ImVec2 min(max.x - size.x - 2 * pad, max.y - size.y - 2 * pad);
        const bool room = !radio.overlaps({min.x, min.y, max.x, max.y});
        if (room && (m_helpPinned || m_modeAge < kHelpSeconds)) {
            reserve(min, max, true);
            writeKeys(pen, {min.x + pad, min.y + pad}, keys);
        } else {
            const std::string hint = "H  controls    Esc  menu";
            const ImVec2 small = pen.measure(hint, 19);
            reserve({max.x - small.x - 2 * pad, max.y - small.y - 10 * s}, max);
            pen.write({max.x - pad, max.y - small.y - 5 * s}, hint, 19, kDim, false, 1);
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
        const float width = std::max(pen.measure(m.name, 20, true).x, pen.measure(distance, 19).x) + 6 * s;
        // The diamond and the words under it move as one, so that neither is left under a readout or on another.
        const Box box = placeBox(p.x, p.y - 10 * s, width, 62 * s, screen.x, screen.y, marks);
        marks.push_back(box);
        const float x = static_cast<float>(box.x0 + box.x1) / 2, head = static_cast<float>(box.y0);
        const ImVec2 at(x, head + 10 * s);
        const ImU32 colour = m.ship ? kWhite : kAccent;
        const float r = (p.inView ? 9 : 7) * s;
        const ImVec2 diamond[] = {{at.x, at.y - r}, {at.x + r, at.y}, {at.x, at.y + r}, {at.x - r, at.y}};
        if (p.inView)
            list.AddPolyline(diamond, 4, colour, 2.5f * s, ImDrawFlags_Closed);
        else
            list.AddConvexPolyFilled(diamond, 4, colour);
        pen.write({x, head + 21 * s}, m.name, 20, colour, true, 0.5f);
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

void Hud::drawMenu(const PauseMenu& menu) {
    m_menuEntries.clear();
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    if (screen.x <= 0 || screen.y <= 0) return;
    ImFont* fallback = ImGui::GetFont();
    ImDrawList& list = *ImGui::GetForegroundDrawList();
    const Pen pen{list, m_text ? m_text : fallback, m_bold ? m_bold : fallback,
                  static_cast<float>(hudScale(screen.x, screen.y))};
    const float s = pen.s, pad = 24 * s;
    const ImVec2 middle(screen.x * 0.5f, screen.y * 0.5f);
    list.AddRectFilled({0, 0}, screen, IM_COL32(0, 0, 0, 150));
    const auto frame = [&](float width, float height) {
        const Box box{middle.x - width / 2, middle.y - height / 2, middle.x + width / 2, middle.y + height / 2};
        pen.plate(box);
        return static_cast<float>(box.y0) + pad;
    };

    if (menu.showingControls()) {
        const std::pair<const char*, std::span<const Key>> pages[] = {
            {"In the ship", kFly}, {"On foot", kWalk}, {"On the hover bike", kRide}};
        float height = 2 * pad + 40 * s;
        for (const auto& [name, keys] : pages) height += 34 * s + keysSize(pen, keys).y;
        const float width = 2 * kKeyColumn * s + 2 * pad;
        // Long pages on a low screen start at its top.
        float y = std::max(frame(width, height), 4 * s);
        for (const auto& [name, keys] : pages) {
            pen.write({middle.x - width / 2 + pad, y}, name, 21, kAccent, true);
            y += 26 * s;
            writeKeys(pen, {middle.x - width / 2 + pad, y}, keys);
            y += keysSize(pen, keys).y + 8 * s;
        }
        pen.write({middle.x, y + 8 * s}, "Esc or Enter to go back", 19, kDim, false, 0.5f);
        return;
    }

    constexpr float kRow = 40, kWidth = 340;
    const float width = kWidth * s + 2 * pad;
    float y = frame(width, 2 * pad + 62 * s + static_cast<float>(kMenuEntries.size()) * kRow * s + 34 * s);
    const float x = middle.x - width / 2 + pad;
    pen.write({x, y}, "Paused", 34, kWhite, true);
    pen.rule({x, y + 46 * s}, kWidth * s);
    y += 62 * s;
    for (size_t i = 0; i < kMenuEntries.size(); ++i, y += kRow * s) {
        const bool chosen = i == menu.selected();
        if (chosen) list.AddRectFilled({x, y + 8 * s}, {x + 4 * s, y + 28 * s}, kAccent);
        pen.write({x + 18 * s, y + 4 * s}, kMenuEntries[i].label, 26, chosen ? kAccent : kWhite, chosen);
        m_menuEntries.push_back({x, y, x + kWidth * s, y + kRow * s});
    }
    pen.write({x, y + 10 * s}, "Loading or quitting drops what is not saved", 18, kDim);
}

std::optional<size_t> Hud::menuEntryAt(f64 x, f64 y) const {
    for (size_t i = 0; i < m_menuEntries.size(); ++i)
        if (const Box& b = m_menuEntries[i]; x >= b.x0 && x < b.x1 && y >= b.y0 && y < b.y1) return i;
    return std::nullopt;
}

} // namespace exo::game
