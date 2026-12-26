#include "gameplay/save.h"

#include "core/config.h"
#include "core/file.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <format>

namespace exo::gameplay {
namespace {

constexpr std::string_view kMagic = "EXODUSSAVE";

u64 checksum(std::string_view text) { // FNV-1a, 64 bit: finds damage; it is no protection against editing
    u64 h = 0xCBF29CE484222325ull;
    for (const char c : text) h = (h ^ static_cast<u8>(c)) * 0x100000001B3ull;
    return h;
}

// Config trims values and reads '#' as a comment, and a player may name a creature anything.
std::string escape(std::string_view s) {
    std::string out;
    for (const char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if (u < 33 || c == '#' || c == '%' || c == ',' || c == '=' || c == '[' || u == 127)
            out += std::format("%{:02X}", u);
        else
            out += c;
    }
    return out;
}

std::string unescape(std::string_view s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned value = 0;
        if (s[i] == '%' && i + 2 < s.size() &&
            std::from_chars(s.data() + i + 1, s.data() + i + 3, value, 16).ptr == s.data() + i + 3) {
            out += static_cast<char>(value);
            i += 2;
        } else {
            out += s[i];
        }
    }
    return out;
}

std::vector<std::string> words(std::string_view s) {
    std::vector<std::string> out;
    while (!s.empty()) {
        const auto at = s.find(' ');
        if (at != 0) out.emplace_back(s.substr(0, at));
        s = at == std::string_view::npos ? std::string_view{} : s.substr(at + 1);
    }
    return out;
}

template <typename T> T parse(std::string_view s, T fallback) {
    T v{};
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    return r.ec == std::errc{} && r.ptr == s.data() + s.size() ? v : fallback;
}

template <typename Range> std::string join(const Range& values) {
    std::string out;
    for (const auto& v : values) {
        if (!out.empty()) out += ' ';
        if constexpr (std::is_convertible_v<decltype(v), std::string_view>)
            out += escape(v);
        else
            out += std::format("{}", v);
    }
    return out;
}

std::string vector3(const dvec3& v) { return std::format("{} {} {}", v.x, v.y, v.z); }

// A header's version, or 0 if the text is not a save at all.
u32 versionOf(std::string_view text) {
    const auto parts = words(text.substr(0, text.find('\n')));
    return parts.size() == 3 && parts[0] == kMagic ? parse<u32>(parts[1], 0) : 0;
}

class Reader {
public:
    explicit Reader(const Config& c) : m_config(c) {}

    std::string text(const std::string& key) const { return m_config.getString(key); }
    i64 integer(const std::string& key, i64 lo, i64 hi, i64 fallback = 0) const {
        return std::clamp(parse<i64>(text(key), fallback), lo, hi);
    }
    f64 number(const std::string& key, f64 fallback) const {
        const f64 v = parse<f64>(text(key), fallback);
        return std::isfinite(v) ? v : fallback;
    }
    dvec3 point(const std::string& key) const {
        const auto w = words(text(key));
        dvec3 v{0.0};
        if (w.size() == 3)
            for (int i = 0; i < 3; ++i) v[i] = parse<f64>(w[static_cast<size_t>(i)], 0.0);
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) ? v : dvec3(0.0);
    }
    std::set<std::string> names(const std::string& key) const {
        std::set<std::string> out;
        for (const auto& w : words(text(key))) out.insert(unescape(w));
        return out;
    }
    std::set<u64> numbers(const std::string& key) const {
        std::set<u64> out;
        for (const auto& w : words(text(key))) out.insert(parse<u64>(w, 0));
        out.erase(0);
        return out;
    }
    // Calls f(name, value) for every key of a section.
    template <typename F> void each(const std::string& section, F&& f) const {
        const std::string prefix = section + ".";
        for (const auto& [key, value] : m_config.values())
            if (key.starts_with(prefix)) f(unescape(std::string_view(key).substr(prefix.size())), value);
    }

private:
    const Config& m_config;
};

constexpr i64 kMany = i64{1} << 40; // far above anything the game can reach, far below overflow

} // namespace

std::string writeSave(const GameState& s) {
    Config c;
    c.set("world.seed", std::format("{}", s.planetSeed));
    c.set("world.body", escape(s.body));
    c.set("world.generator", std::format("{}", s.generatorVersion));
    c.set("world.play_time", std::format("{}", s.playTime));
    c.set("player.credits", std::format("{}", s.credits));
    c.set("player.debt", std::format("{}", s.debt));
    c.set("player.on_foot", s.player.onFoot ? "1" : "0");
    c.set("player.position", vector3(s.player.position));
    c.set("player.yaw", std::format("{}", s.player.yaw));
    c.set("player.pitch", std::format("{}", s.player.pitch));
    c.set("player.upgrades", join(s.upgrades));
    c.set("ship.frame", escape(s.ship.frame));
    c.set("ship.position", vector3(s.ship.position));
    c.set("ship.velocity", vector3(s.ship.velocity));
    c.set("ship.orientation", std::format("{} {} {} {}", s.ship.orientation.w, s.ship.orientation.x,
                                          s.ship.orientation.y, s.ship.orientation.z));
    c.set("ship.angular_velocity", vector3(s.ship.angularVelocity));
    c.set("ship.throttle", std::format("{}", s.ship.throttle));
    c.set("ship.gear_down", s.ship.gearDown ? "1" : "0");
    c.set("ship.assist", s.ship.assist ? "1" : "0");
    c.set("ship.placed", s.ship.placed ? "1" : "0");
    c.set("ship.landed", s.ship.landed ? "1" : "0");
    c.set("ship.hull", std::format("{}", s.ship.hull));
    c.set("ship.fuel", std::format("{}", s.ship.fuel));
    c.set("bike.placed", s.bike.placed ? "1" : "0");
    c.set("bike.position", vector3(s.bike.position));
    c.set("bike.facing", vector3(s.bike.facing));
    c.set("world.sky_time", std::format("{}", s.skyTime));
    c.set("story.flags", join(s.flags));
    c.set("story.used", join(s.used));
    c.set("story.completed", join(s.completed));
    c.set("story.offered", join(s.offered));
    c.set("story.radio", join(s.radio));
    c.set("world.scanned", join(s.scanned));
    c.set("world.collected", join(s.collected));
    c.set("job.id", escape(s.job));
    c.set("job.progress", std::format("{}", s.jobProgress));
    c.set("station.period", std::format("{}", s.marketPeriod));
    c.set("station.done", join(s.contractsDone));
    c.set("station.contract", escape(s.contract));
    c.set("station.size", std::format("{}", s.contractSize));
    c.set("station.progress", std::format("{}", s.contractProgress));
    for (const auto& [id, n] : s.sold) c.set("sold." + escape(id), std::format("{}", n));
    c.set("ships.flown", escape(s.hullType));
    c.set("ships.owned", join(s.ownedShips));
    c.set("crew.aboard", join(s.crew));
    c.set("heat.level", std::format("{}", s.heat.level));
    c.set("heat.timer", std::format("{}", s.heat.timer));
    for (const auto& [id, n] : s.cargo) c.set("cargo." + escape(id), std::format("{}", n));
    for (const auto& [id, n] : s.storage) c.set("storage." + escape(id), std::format("{}", n));
    for (const auto& [id, n] : s.standing) c.set("standing." + escape(id), std::format("{}", n));
    for (const auto& [id, option] : s.chosen) c.set("chosen." + escape(id), escape(option));
    for (const auto& [id, counts] : s.eventCounts) c.set("events." + escape(id), join(counts));
    for (const auto& [id, d] : s.discoveries)
        c.set("discovery." + escape(id), std::format("{} {} {} {} {} {}", d.count, d.playTime, d.direction.x,
                                                     d.direction.y, d.direction.z, escape(d.customName)));
    const std::string body = c.toString();
    return std::format("{} {} {:016x}\n{}", kMagic, kSaveVersion, checksum(body), body);
}

Result<GameState> readSave(std::string_view text) {
    const u32 version = versionOf(text);
    if (version == 0) return Error{"not a save file"};
    if (version > kSaveVersion) return Error{"the save was made by a newer version of the game"};
    const auto eol = text.find('\n');
    if (eol == std::string_view::npos) return Error{"the save is cut off"};
    const std::string_view body = text.substr(eol + 1);
    if (words(text.substr(0, eol))[2] != std::format("{:016x}", checksum(body))) return Error{"the save is damaged"};
    auto config = Config::parse(body);
    if (!config) return Error{config.error()};
    // When the format changes: upgrade `config` here, one version at a time.

    const Reader r(*config);
    GameState s;
    s.planetSeed = parse<u64>(r.text("world.seed"), 0);
    s.body = unescape(r.text("world.body"));
    s.generatorVersion = parse<u32>(r.text("world.generator"), 0);
    s.playTime = std::max(0.0, r.number("world.play_time", 0.0));
    s.credits = r.integer("player.credits", 0, kMany);
    s.debt = r.integer("player.debt", 0, kMany);
    s.player.onFoot = r.text("player.on_foot") == "1";
    s.player.position = r.point("player.position");
    s.player.yaw = r.number("player.yaw", 0.0);
    s.player.pitch = r.number("player.pitch", 0.0);
    s.upgrades = r.names("player.upgrades");
    s.ship.frame = unescape(r.text("ship.frame"));
    s.ship.position = r.point("ship.position");
    s.ship.velocity = r.point("ship.velocity");
    if (const auto w = words(r.text("ship.orientation")); w.size() == 4) {
        const dquat q(parse<f64>(w[0], 1.0), parse<f64>(w[1], 0.0), parse<f64>(w[2], 0.0), parse<f64>(w[3], 0.0));
        const f64 length = glm::length(q);
        if (std::isfinite(length) && length > 0.5 && length < 2.0) s.ship.orientation = q;
    }
    s.ship.landed = r.text("ship.landed") == "1";
    s.ship.angularVelocity = r.point("ship.angular_velocity");
    s.ship.throttle = std::clamp(r.number("ship.throttle", 0.0), -1.0, 1.0);
    s.ship.gearDown = r.text("ship.gear_down") == "1";
    s.ship.assist = r.text("ship.assist") != "0";
    s.ship.placed = r.text("ship.placed") == "1";
    s.ship.hull = std::clamp(r.number("ship.hull", 1.0), 0.0, 1.0);
    if (s.ship.hull <= 0.0) s.ship = {}; // never reload as a wreck
    s.ship.fuel = std::clamp(r.number("ship.fuel", 1.0), 0.0, 1.0);
    s.bike.position = r.point("bike.position");
    s.bike.facing = r.point("bike.facing");
    s.bike.placed = r.text("bike.placed") == "1" && glm::length(s.bike.position) > 1.0;
    s.skyTime = r.number("world.sky_time", -1.0);
    s.flags = r.names("story.flags");
    s.used = r.names("story.used");
    s.completed = r.names("story.completed");
    s.offered = r.names("story.offered");
    for (const auto& w : words(r.text("story.radio"))) s.radio.push_back(unescape(w));
    s.scanned = r.numbers("world.scanned");
    s.collected = r.numbers("world.collected");
    s.job = unescape(r.text("job.id"));
    s.jobProgress = r.integer("job.progress", 0, kMany);
    s.marketPeriod = r.integer("station.period", 0, kMany);
    s.contractsDone = r.names("station.done");
    s.contract = unescape(r.text("station.contract"));
    s.contractSize = r.integer("station.size", 1, 100, 1);
    s.contractProgress = r.integer("station.progress", 0, kMany);
    s.hullType = unescape(r.text("ships.flown"));
    s.ownedShips = r.names("ships.owned");
    s.crew = r.names("crew.aboard");
    s.heat.level = r.integer("heat.level", 0, 5);
    s.heat.timer = std::max(0.0, r.number("heat.timer", 0.0));
    const auto pile = [&](const char* section, std::map<std::string, i64>& out) {
        r.each(section, [&](const std::string& id, const std::string& v) {
            if (const i64 n = std::min(parse<i64>(v, 0), kMany); n > 0) out[id] = n;
        });
    };
    pile("cargo", s.cargo);
    pile("storage", s.storage);
    pile("sold", s.sold);
    r.each("standing", [&](const std::string& id, const std::string& v) {
        s.standing[id] = std::clamp<i64>(parse<i64>(v, 0), -100, 100);
    });
    r.each("chosen", [&](const std::string& id, const std::string& v) { s.chosen[id] = unescape(v); });
    r.each("events", [&](const std::string& id, const std::string& v) {
        for (const auto& w : words(v)) s.eventCounts[id].push_back(std::clamp<i64>(parse<i64>(w, 0), 0, kMany));
    });
    r.each("discovery", [&](const std::string& id, const std::string& v) {
        const auto w = words(v);
        if (w.size() < 5) return;
        Discovery d;
        d.count = std::clamp<i64>(parse<i64>(w[0], 1), 1, kMany);
        const auto finite = [](const std::string& word) {
            const f64 x = parse<f64>(word, 0.0);
            return std::isfinite(x) ? x : 0.0;
        };
        d.playTime = std::max(0.0, finite(w[1]));
        for (int i = 0; i < 3; ++i) d.direction[i] = finite(w[2 + static_cast<size_t>(i)]);
        if (w.size() > 5) d.customName = unescape(w[5]);
        s.discoveries[id] = std::move(d);
    });
    return s;
}

Status saveGame(const std::string& path, const GameState& state) {
    if (auto old = readTextFile(path)) {
        if (versionOf(*old) > kSaveVersion) return Error{"not overwriting a save from a newer version: " + path};
        if (readSave(*old).ok()) {
            if (auto backup = writeFileAtomic(path + ".bak", *old); !backup) return backup;
        }
    }
    return writeFileAtomic(path, writeSave(state));
}

Result<LoadedGame> loadGame(const std::string& path) {
    auto text = readTextFile(path);
    std::string why = text ? std::string() : text.error();
    if (text) {
        auto state = readSave(*text);
        if (state) return LoadedGame{std::move(*state), false};
        why = state.error();
        // A newer save is not damaged, and falling back would lose progress.
        if (versionOf(*text) > kSaveVersion) return Error{why};
    }
    auto backup = readTextFile(path + ".bak");
    if (!backup) return Error{why};
    auto state = readSave(*backup);
    if (!state) return Error{why};
    if (text) (void)writeFileAtomic(path + ".damaged", *text);
    return LoadedGame{std::move(*state), true};
}

} // namespace exo::gameplay
