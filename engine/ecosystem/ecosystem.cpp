#include "ecosystem/ecosystem.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace exo::ecosystem {
namespace {

constexpr f64 kTwoPi = 2.0 * std::numbers::pi;
constexpr f64 kNightBelow = -0.05; // sine of the sun's height at which day animals turn in
constexpr f64 kAlarmSeconds = 6.0;
constexpr f64 kBite = 2.5; // metres

// `v` without its part along the local vertical, unit length. `fallback` when nothing is left.
dvec3 level(const dvec3& v, const dvec3& up, const dvec3& fallback) {
    const dvec3 flat = v - up * glm::dot(v, up);
    const f64 length = glm::length(flat);
    return length > 1e-9 ? flat / length : fallback;
}

u32 cellsPerSide(u8 lvl) { return u32{1} << lvl; }

} // namespace

Ecosystem::Ecosystem(const PlanetSurface& surface, Bestiary bestiary)
    : m_surface(surface), m_bestiary(std::move(bestiary)) {}

dvec3 Ecosystem::ground(const dvec3& direction) const {
    const dvec3 d = glm::normalize(direction);
    return d * (m_surface.desc().radius + m_surface.elevation(d, 1.0));
}

dvec3 Ecosystem::offset(const dvec3& from, f64 bearing, f64 metres) const {
    const TangentFrame here = tangentFrame(glm::normalize(from));
    return ground(from + (here.north * std::cos(bearing) + here.east * std::sin(bearing)) * metres);
}

f64 Ecosystem::roll(u64 id, u64& draws) const { return toUnitInterval(mix64(id ^ mix64(++draws))); }

bool Ecosystem::addGroup(const std::string& species, const dvec3& home, u32 size) {
    const Species* s = m_bestiary.find(species);
    if (!s || size == 0) return false;
    const u64 id = m_surface.desc().seed.child("placed creatures").child(species.c_str(), m_placedCount++).value;
    m_placed.push_back({id, static_cast<u16>(s - m_bestiary.species.data()), glm::normalize(home), size});
    return true;
}

bool Ecosystem::addTrail(const std::string& species, const dvec3& from, const dvec3& to) {
    const Species* s = m_bestiary.find(species);
    if (!s || !addGroup(species, from, s->groupMax)) return false;
    m_trails.push_back({static_cast<u16>(s - m_bestiary.species.data()), glm::normalize(from), glm::normalize(to)});
    return true;
}

void Ecosystem::wake(const Group& group) {
    const Species& species = m_bestiary.species[group.species];
    Live live;
    live.group = group;
    live.anchor = ground(group.home);
    live.goal = live.anchor;
    for (u32 i = 0; i < group.size; ++i) {
        Animal a;
        a.id = animalId(group.id, i);
        a.group = group.id;
        a.species = group.species;
        const f64 spread = species.height * 2.5 * std::sqrt(static_cast<f64>(group.size));
        const f64 bearing = roll(a.id, a.draws) * kTwoPi;
        a.position = offset(live.anchor, bearing, roll(a.id, a.draws) * spread);
        const dvec3 up = glm::normalize(a.position);
        const f64 facing = roll(a.id, a.draws) * kTwoPi;
        const TangentFrame here = tangentFrame(up);
        a.heading = here.north * std::cos(facing) + here.east * std::sin(facing);
        a.scale = 0.75 + 0.35 * roll(a.id, a.draws);
        a.goal = a.position;
        a.stride = roll(a.id, a.draws) * kTwoPi;
        if (species.activity == Activity::Night) a.state = State::Hidden, a.dug = 1.0;
        m_animals.push_back(a);
    }
    m_live.emplace(group.id, live);
}

void Ecosystem::populateAround(const dvec3& position) {
    // Sleep the groups that are now too far away.
    for (auto it = m_live.begin(); it != m_live.end();) {
        if (glm::distance(it->second.anchor, position) > m_bestiary.exit) {
            std::erase_if(m_animals, [&](const Animal& a) { return a.group == it->first; });
            it = m_live.erase(it);
        } else {
            ++it;
        }
    }
    const PlanetDesc& planet = m_surface.desc();
    const dvec3 up = glm::normalize(position);
    const dvec3 below = ground(up);
    if (glm::distance(below, position) > m_bestiary.enter) return; // too high up to see any

    const auto consider = [&](const Group& g) {
        if (m_live.contains(g.id)) return;
        // Cheap test on the sphere first; the height needs a surface query.
        const dvec3 rough = g.home * glm::length(below);
        if (glm::distance(rough, position) > 2.0 * m_bestiary.enter) return;
        if (glm::distance(ground(g.home), position) <= m_bestiary.enter) wake(g);
    };
    for (const Group& g : m_placed) consider(g);

    // The cells under a grid of points around the observer, finer than a cell is wide.
    const f64 cell = planet.radius * 1.2 / cellsPerSide(m_bestiary.level);
    const f64 reach = m_bestiary.enter + cell;
    const f64 spacing = cell * 0.4;
    const int n = static_cast<int>(std::ceil(reach / spacing));
    const TangentFrame here = tangentFrame(up);
    std::vector<u64> keys;
    for (int i = -n; i <= n; ++i)
        for (int j = -n; j <= n; ++j) {
            const dvec3 d = glm::normalize(below + (here.east * f64(i) + here.north * f64(j)) * spacing);
            const FacePoint p = directionToFace(d);
            const u32 side = cellsPerSide(m_bestiary.level);
            const auto index = [side](f64 v) { return std::min(static_cast<u32>(std::max(v, 0.0) * side), side - 1); };
            keys.push_back(PatchId{p.face, m_bestiary.level, index(p.s), index(p.t)}.key());
        }
    std::sort(keys.begin(), keys.end());
    keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    // Forget far cells; they are cheap to draw again.
    if (m_cells.size() > 4 * keys.size())
        std::erase_if(m_cells, [&](const auto& c) { return !std::binary_search(keys.begin(), keys.end(), c.first); });
    for (const u64 key : keys) {
        auto found = m_cells.find(key);
        if (found == m_cells.end())
            found = m_cells.emplace(key, populate(m_surface, m_bestiary, PatchId::fromKey(key))).first;
        for (const Group& g : found->second) consider(g);
    }
}

void Ecosystem::update(f64 seconds, const Observer& observer, const Sky& sky) {
    populateAround(observer.position);
    m_time = std::min(m_time + std::max(seconds, 0.0), kStep * kMaxSteps);
    for (; m_time >= kStep * 0.999; m_time -= kStep) step(observer, sky);
}

// The hunter's turn: creep closer, circle, then rush.
void Ecosystem::hunt(Animal& a, Live& live, const Observer& observer) {
    const Species& species = m_bestiary.species[a.species];
    const dvec3 up = glm::normalize(a.position);
    const f64 distance = glm::distance(a.position, observer.position);
    if (a.state == State::Charge) {
        a.goal = observer.position;
        a.speed = species.runSpeed;
        if (distance <= kBite + species.height) {
            m_events.push_back({Event::Type::Attack, a.id, a.species});
            // One bite, then it backs off for a while.
            live.alarm = kAlarmSeconds * 2;
            live.danger = observer.position;
        }
        return;
    }
    if (a.state != State::Stalk) {
        a.state = State::Stalk;
        a.timer = 12.0 + 8.0 * roll(a.id, a.draws);
    }
    const f64 circle = std::min(species.flee * 1.5, 25.0);
    const dvec3 out = level(a.position - observer.position, up, a.heading);
    const dvec3 around = glm::cross(up, out);
    a.goal = a.position + (around * 6.0 - out * std::clamp(distance - circle, -6.0, 6.0));
    a.speed = distance > circle * 2 ? species.walkSpeed * 2.0 : species.walkSpeed;
    if (a.timer <= 0.0 && distance < circle * 2) a.state = State::Charge;
}

void Ecosystem::think(Animal& a, Live& live, const Observer& observer, bool active) {
    const Species& species = m_bestiary.species[a.species];
    const dvec3 up = glm::normalize(a.position);
    const f64 distance = glm::distance(a.position, observer.position);

    if (live.alarm > 0.0) {
        if (species.body == BodyPlan::Burrower) {
            a.state = State::Hidden;
            a.speed = 0.0;
            return;
        }
        a.state = State::Flee;
        a.speed = species.runSpeed;
        a.goal = a.position + level(a.position - live.danger, up, a.heading) * 20.0;
        return;
    }
    if (!active) {
        const bool out = species.body == BodyPlan::Grazer;
        a.state = out ? State::Sleep : State::Hidden;
        a.speed = 0.0;
        return;
    }
    if (species.hunt > 0 && observer.prey && distance < species.hunt) return hunt(a, live, observer);
    if (distance < species.notice * observer.loudness) {
        a.state = State::Alert;
        a.speed = 0.0;
        a.goal = a.position + level(observer.position - a.position, up, a.heading);
        return;
    }
    const bool deciding = a.timer <= 0.0 || a.state == State::Alert || a.state == State::Flee ||
                          a.state == State::Sleep || a.state == State::Hidden || a.state == State::Stalk ||
                          a.state == State::Charge;
    const bool strayed = glm::distance(a.position, live.anchor) >
                         species.height * 4.0 * std::sqrt(static_cast<f64>(live.group.size)) + 4.0;
    if (strayed && a.state != State::Walk) a.timer = 0.0;
    if (deciding || (strayed && a.state != State::Walk)) {
        const f64 choice = roll(a.id, a.draws);
        a.timer = 2.0 + 6.0 * roll(a.id, a.draws);
        if (strayed || choice < 0.35) {
            a.state = State::Walk;
            const f64 spread = species.height * 2.5 * std::sqrt(static_cast<f64>(live.group.size));
            const f64 bearing = roll(a.id, a.draws) * kTwoPi;
            a.goal = offset(live.anchor, bearing, roll(a.id, a.draws) * spread);
        } else {
            a.state = choice < 0.8 ? State::Graze : State::Idle;
        }
    }
    a.speed = a.state == State::Walk ? species.walkSpeed * (strayed ? 1.8 : 1.0) : 0.0;
    if (a.state == State::Walk && glm::distance(a.position, a.goal) < 0.5) a.state = State::Graze, a.speed = 0.0;
}

void Ecosystem::step(const Observer& observer, const Sky& sky) {
    // Groups first: where each grazes, and whether something frightens it.
    for (auto& [id, live] : m_live) {
        const Species& species = m_bestiary.species[live.group.species];
        const dvec3 up = glm::normalize(live.anchor);
        live.alarm = std::max(live.alarm - kStep, 0.0);
        live.timer -= kStep;
        if (live.timer <= 0.0) {
            live.timer = 20.0 + 30.0 * roll(id, live.draws);
            const f64 bearing = roll(id, live.draws) * kTwoPi;
            live.goal = offset(live.group.home, bearing, roll(id, live.draws) * species.roam);
        }
        const dvec3 way = live.goal - live.anchor;
        if (glm::length(way) > 1.0) live.anchor += level(way, up, dvec3(0.0)) * species.walkSpeed * 0.3 * kStep;
    }
    std::unordered_map<u64, std::pair<dvec3, u32>> frightened; // group -> sum of positions, animals
    std::vector<dvec3> hunters;
    for (const Animal& a : m_animals)
        if (m_bestiary.species[a.species].hunt > 0 && a.state != State::Hidden) hunters.push_back(a.position);

    for (const Animal& a : m_animals) {
        const Species& species = m_bestiary.species[a.species];
        if (a.state == State::Hidden && species.body != BodyPlan::Burrower) continue;
        Live& live = m_live.at(a.group);
        dvec3 danger{0.0};
        bool scared = false;
        // A hunter is not afraid of the person it hunts, only of something much louder, like a ship.
        if ((species.hunt == 0 || !observer.prey) &&
            glm::distance(a.position, observer.position) < species.flee * observer.loudness)
            scared = true, danger = observer.position;
        if (species.hunt == 0)
            for (const dvec3& h : hunters)
                if (glm::distance(a.position, h) < species.notice) scared = true, danger = h;
        if (!scared) continue;
        if (live.alarm <= 0.0) m_events.push_back({Event::Type::Alarm, a.id, a.species});
        live.alarm = kAlarmSeconds; // one animal's fright is the whole group's
        live.danger = danger;
    }

    std::vector<dvec3> directions;
    std::vector<size_t> moving;
    std::vector<dvec3> next(m_animals.size());
    for (size_t i = 0; i < m_animals.size(); ++i) {
        Animal& a = m_animals[i];
        const Species& species = m_bestiary.species[a.species];
        Live& live = m_live.at(a.group);
        const dvec3 up = glm::normalize(a.position);
        const f64 height = glm::dot(up, sky.sunDirection);
        const bool active = species.activity == Activity::Day ? height > kNightBelow
                                                              : height <= kNightBelow || sky.storm;
        a.timer -= kStep;
        think(a, live, observer, active);

        const f64 digging = a.state == State::Hidden ? 1.0 : 0.0;
        a.dug += std::clamp(digging - a.dug, -2.0 * kStep, 2.0 * kStep);

        dvec3 want = a.speed > 0.0 || a.state == State::Alert ? level(a.goal - a.position, up, a.heading) : a.heading;
        // Keep a body's width from the others of the group.
        dvec3 push(0.0);
        for (const Animal& other : m_animals) {
            if (other.group != a.group || other.id == a.id) continue;
            const dvec3 apart = a.position - other.position;
            const f64 d = glm::length(apart), room = species.height * 1.6;
            if (d < room && d > 1e-6) push += apart / d * (1.0 - d / room);
        }
        if (a.speed > 0.0) {
            want = level(want + push * 1.5, up, want);
        } else if ((a.state == State::Graze || a.state == State::Idle) && glm::length(push) > 0.4) {
            // Standing in each other: step apart.
            a.state = State::Walk;
            a.goal = a.position + level(push, up, a.heading) * species.height * 2.0;
            a.timer = 2.0;
        }
        const f64 turn = std::min(1.0, kStep * (a.speed > species.walkSpeed * 1.5 ? 6.0 : 2.5));
        a.heading = level(a.heading + (want - a.heading) * turn, up, want);
        if (a.speed <= 0.0) continue;
        next[i] = a.position + a.heading * a.speed * kStep;
        directions.push_back(glm::normalize(next[i]));
        moving.push_back(i);
    }

    std::vector<f64> heights(directions.size());
    m_surface.elevations(directions, 1.0, heights);
    const PlanetDesc& planet = m_surface.desc();
    for (size_t k = 0; k < moving.size(); ++k) {
        Animal& a = m_animals[moving[k]];
        const Species& species = m_bestiary.species[a.species];
        const dvec3 to = directions[k] * (planet.radius + heights[k]);
        const f64 run = a.speed * kStep;
        const f64 rise = std::abs(glm::length(to) - glm::length(a.position));
        if (heights[k] < planet.seaLevel + 0.3 || rise > species.maxSlope * run + 0.02) {
            // Water or a cliff: stay, turn aside and think again.
            const dvec3 up = glm::normalize(a.position);
            a.heading = level(glm::cross(up, a.heading) * (a.id & 1 ? 1.0 : -1.0), up, a.heading);
            a.goal = a.position + a.heading * 8.0;
            continue;
        }
        a.position = to;
        a.stride = std::fmod(a.stride + run / (species.height * a.scale) * 2.6, kTwoPi);
    }

    // A group that runs takes its grazing ground with it, and drifts home later.
    for (const Animal& a : m_animals)
        if (a.state == State::Flee) {
            auto& sum = frightened[a.group];
            sum.first += a.position;
            ++sum.second;
        }
    for (const auto& [id, sum] : frightened) {
        Live& live = m_live.at(id);
        live.anchor = sum.first / static_cast<f64>(sum.second);
    }
}

bool Ecosystem::spot(const dvec3& eye, const dvec3& forward, f64 range, f64 cone, Sighting& out,
                     u64 keep) const {
    f64 best = std::cos(cone);
    bool found = false;
    const dvec3 look = glm::normalize(forward);
    for (const Animal& a : m_animals) {
        if (a.state == State::Hidden) continue;
        const dvec3 up = glm::normalize(a.position);
        const dvec3 body = a.position + up * m_bestiary.species[a.species].height * a.scale * 0.7;
        const f64 distance = glm::distance(eye, body);
        if (distance > range || distance < 1e-6) continue;
        const f64 aim = glm::dot((body - eye) / distance, look);
        const bool kept = a.id == keep && aim >= std::cos(cone);
        if (!kept && aim < best) continue;
        best = aim;
        found = true;
        out = {a.id, a.species, distance, up};
        if (kept) break;
    }
    return found;
}

void Ecosystem::footprints(const dvec3& position, f64 radius, std::vector<Footprint>& out) const {
    out.clear();
    const f64 planetRadius = m_surface.desc().radius;
    const dvec3 here = glm::normalize(position);
    // Finding the ground under a print is the costly part, so prints that cannot be in range are dropped first. No
    // ground is lower than this, so the distance along this sphere is never more than the true distance.
    const f64 lowest = planetRadius + std::min(m_surface.desc().minElevation, 0.0);
    const auto outOfReach = [&](const dvec3& direction, f64 reach) {
        return glm::distance(glm::normalize(direction), here) * lowest > reach;
    };

    for (const Trail& trail : m_trails) {
        const Species& species = m_bestiary.species[trail.species];
        const dvec3 along = trail.to - trail.from;
        const f64 length = glm::length(along) * planetRadius; // the chord is close enough for a walk
        if (length < 1.0) continue;
        const f64 stride = species.height * 1.4;
        const i64 steps = static_cast<i64>(length / stride);
        // Only the part of the trail that passes near.
        const f64 nearest = glm::dot(here - trail.from, along) / glm::dot(along, along) * length;
        const i64 first = std::max<i64>(0, static_cast<i64>((nearest - radius) / stride));
        const i64 last = std::min<i64>(steps, static_cast<i64>((nearest + radius) / stride) + 1);
        const dvec3 forward = level(along, trail.from, dvec3(1, 0, 0));
        const dvec3 side = glm::cross(forward, trail.from);
        for (i64 i = first; i <= last; ++i) {
            const f64 d = i * stride;
            const f64 wander = std::sin(d / 37.0) * 5.0 + std::sin(d / 13.0) * 1.5;
            const f64 foot = (i & 1 ? 0.3 : -0.3) * species.height;
            const dvec3 direction = trail.from + along * (d / length) + side * ((wander + foot) / planetRadius);
            if (outOfReach(direction, radius)) continue;
            const u64 key = static_cast<u64>(&trail - m_trails.data()) << 32 | static_cast<u64>(i);
            const dvec3 p = printGround(key, [&] { return ground(direction); });
            if (glm::distance(p, position) <= radius)
                out.push_back({p, level(forward, glm::normalize(p), forward), species.height * 0.22});
        }
    }

    // A ring of prints around each hunter's lair.
    for (const auto& [id, live] : m_live) {
        const Species& species = m_bestiary.species[live.group.species];
        if (species.hunt == 0) continue;
        const f64 ring = std::max(species.roam * 0.6, 8.0);
        const int count = static_cast<int>(kTwoPi * ring / (species.height * 1.2));
        if (outOfReach(live.group.home, radius + ring + 1.0)) continue;
        const u64 lairKey = mix64(id);
        const dvec3 lair = printGround(lairKey, [&] { return ground(live.group.home); });
        for (int i = 0; i < count; ++i) {
            const f64 bearing = kTwoPi * i / count;
            const dvec3 p = printGround(lairKey + static_cast<u64>(i) + 1,
                                        [&] { return offset(lair, bearing, ring + (i & 1 ? 0.35 : -0.35)); });
            if (glm::distance(p, position) > radius) continue;
            const TangentFrame t = tangentFrame(glm::normalize(p));
            out.push_back({p, t.east * std::cos(bearing) - t.north * std::sin(bearing), species.height * 0.3});
        }
    }
}

} // namespace exo::ecosystem
