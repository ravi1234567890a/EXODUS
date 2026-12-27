#include "place/place.h"

#include "core/random.h"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace exo::place {
namespace {

constexpr f64 kTau = 6.283185307179586;

// "name 1 2 3": a word, then numbers, of which those past `needed` may be left off.
struct Entry {
    std::string word;
    std::vector<f64> numbers;
};

Result<Entry> entry(const std::string& key, const std::string& text, bool named, size_t needed) {
    std::istringstream in(text);
    Entry e;
    if (named) in >> e.word;
    for (f64 value = 0.0; in >> value;) e.numbers.push_back(value);
    if ((named && e.word.empty()) || e.numbers.size() < needed || !in.eof())
        return Error{"places: " + key + " = " + text + ": expected " + (named ? "a model name and " : "") +
                     std::to_string(needed) + " numbers"};
    return e;
}

f64 at(const Entry& e, size_t index, f64 fallback) { return index < e.numbers.size() ? e.numbers[index] : fallback; }

} // namespace

Result<std::map<std::string, Place>> parsePlaces(const Config& config) {
    std::map<std::string, Place> places;
    for (const auto& [full, text] : config.values()) {
        const size_t dot = full.find('.');
        if (dot == std::string::npos) return Error{"places: " + full + " is outside any section"};
        Place& p = places[full.substr(0, dot)];
        const std::string key = full.substr(dot + 1);
        if (key.starts_with("prop")) { // model east north yaw(degrees) [lift]
            auto e = entry(full, text, true, 3);
            if (!e) return Error{e.error()};
            p.props.push_back({e->word, e->numbers[0], e->numbers[1], e->numbers[2] * kTau / 360.0, at(*e, 3, 0.0)});
        } else if (key.starts_with("light")) { // east north up, red green blue, period share size
            auto e = entry(full, text, false, 6);
            if (!e) return Error{e.error()};
            const auto& n = e->numbers;
            p.lights.push_back({{n[0], n[1], n[2]},
                                vec3(static_cast<f32>(n[3]), static_cast<f32>(n[4]), static_cast<f32>(n[5])),
                                at(*e, 6, 0.0), at(*e, 7, 0.5), at(*e, 8, 0.3)});
        } else if (key.starts_with("pass") || key.starts_with("circle")) { // model count height reach speed [scale]
            auto e = entry(full, text, true, 4);
            if (!e) return Error{e.error()};
            const auto& n = e->numbers;
            if (n[0] < 0 || n[0] > 32 || n[2] <= 0 || n[3] <= 0) return Error{"places: " + full + " is out of range"};
            p.traffic.push_back(
                {e->word, static_cast<u32>(n[0]), n[1], n[2], n[3], at(*e, 4, 1.0), key.starts_with("circle")});
        } else if (key == "motes") { // count size red green blue [night glow]
            auto e = entry(full, text, false, 5);
            if (!e) return Error{e.error()};
            const auto& n = e->numbers;
            p.motes.count = static_cast<u32>(std::clamp(n[0], 0.0, 4000.0));
            p.motes.size = n[1];
            p.motes.colour = vec3(static_cast<f32>(n[2]), static_cast<f32>(n[3]), static_cast<f32>(n[4]));
            p.motes.nightGlow = at(*e, 5, 0.0);
        } else if (key == "wind") { // east north up
            auto e = entry(full, text, false, 3);
            if (!e) return Error{e.error()};
            p.motes.wind = {e->numbers[0], e->numbers[1], e->numbers[2]};
        } else if (key == "outpost") { // metres east and north of a site
            auto e = entry(full, text, false, 2);
            if (!e) return Error{e.error()};
            p.outpost = true;
            p.east = e->numbers[0];
            p.north = e->numbers[1];
        } else {
            return Error{"places: unknown key " + full};
        }
    }
    return places;
}

Result<std::map<std::string, Place>> loadPlaces(const std::string& path) {
    auto config = Config::load(path);
    if (!config) return Error{config.error()};
    return parsePlaces(*config);
}

std::vector<dvec3> outpostSites() {
    // Written out, so that every machine has exactly the same ones: every 60 degrees round, 12 degrees north and south.
    constexpr f64 kC = 0.9781476007338057, kS = 0.20791169081775934, kH = 0.8660254037844386;
    return {{kC, kS, 0.0},        {0.5 * kC, -kS, kH * kC}, {-0.5 * kC, kS, kH * kC},
            {-kC, -kS, 0.0},      {-0.5 * kC, kS, -kH * kC}, {0.5 * kC, -kS, -kH * kC}};
}

dvec3 arrivalSite(const dvec3& sun) {
    dvec3 best(1.0, 0.0, 0.0);
    f64 off = 10.0;
    for (const dvec3& site : outpostSites()) {
        const f64 d = std::abs(glm::dot(site, glm::normalize(sun)) - 0.6);
        if (d < off) off = d, best = site;
    }
    return best;
}

Flight flightAt(const Traffic& t, u32 index, f64 seconds) {
    // Spread by the golden ratio, so that no two craft keep company.
    const f64 spread = std::fmod((index + 1) * 0.6180339887498949, 1.0);
    Flight f;
    if (t.circles) {
        const f64 radius = t.reach * (1.0 + 0.45 * spread);
        const f64 turn = index % 2 == 0 ? 1.0 : -1.0;
        const f64 angle = spread * kTau + turn * seconds * t.speed / radius;
        f.offset = {radius * std::cos(angle), radius * std::sin(angle), t.height * (spread - 0.5) * 2.0};
        f.heading = {-turn * std::sin(angle), turn * std::cos(angle), 0.0};
        return f;
    }
    const f64 bearing = spread * kTau;
    f.heading = {std::sin(bearing), std::cos(bearing), 0.0};
    const dvec3 aside(f.heading.y, -f.heading.x, 0.0);
    // The first starts near by, so that there is something in the sky when the game begins.
    const f64 along = std::fmod(seconds * t.speed + t.reach * (0.85 + 1.3 * index * spread), 2.0 * t.reach) - t.reach;
    f.offset = f.heading * along + aside * (t.reach * 0.22 * (spread - 0.3)) +
               dvec3(0.0, 0.0, t.height * (1.0 + 0.35 * spread * index));
    return f;
}

bool lit(const Light& light, u32 index, f64 seconds) {
    if (light.period <= 0.0) return true;
    return std::fmod(seconds / light.period + index * 0.27, 1.0) < light.share;
}

void Drift::create(u32 count, u64 seed) {
    Random random(Seed{seed}.child("motes"));
    m_seeds.clear();
    for (u32 i = 0; i < count; ++i) {
        dvec3 s{0.0};
        s.x = random.range(0.0, 2.0 * kHalf);
        s.y = random.range(0.0, 2.0 * kHalf);
        s.z = random.range(0.0, 2.0 * kHalf);
        m_seeds.push_back(s);
    }
}

void Drift::update(const dvec3& velocity, f64 delta) {
    m_moved += velocity * delta;
    m_time += delta;
}

dvec3 Drift::position(u32 index, const dvec3& eye) const {
    // Each wanders a little of its own, so that they do not move as one sheet.
    const f64 phase = index * 2.39996;
    const dvec3 sway(std::sin(m_time * 0.9 + phase), std::sin(m_time * 0.7 + phase * 1.7),
                     std::sin(m_time * 1.1 + phase * 0.6));
    const dvec3 p = m_seeds[index] + m_moved + sway * 0.35 - eye;
    constexpr f64 kSide = 2.0 * kHalf;
    const auto wrap = [](f64 v) { return v - kSide * std::floor(v / kSide) - kHalf; };
    return eye + dvec3(wrap(p.x), wrap(p.y), wrap(p.z));
}

} // namespace exo::place
