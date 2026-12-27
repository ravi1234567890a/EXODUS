#include "gameplay/wardens.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/quaternion.hpp>

namespace exo::gameplay {
namespace {
constexpr f64 kSweep = 1.2;       // radians either side that a watching warden turns through
constexpr f64 kSweepPeriod = 8.0; // seconds
constexpr f64 kSentFrom = 60.0;   // metres from where the player was seen that drones arrive
constexpr f64 kSearchRadius = 15.0;
constexpr f64 kAirHeight = 25.0;  // metres over the ground that the air hunter flies
constexpr f64 kShaken = 250.0;    // metres at which a bounty hunter gives up

dvec3 level(const dvec3& v, const dvec3& up) { return v - up * glm::dot(v, up); }
} // namespace

dvec3 Wardens::onGround(const dvec3& p) const {
    const dvec3 up = glm::normalize(p);
    return up * (m_surface.desc().radius + m_surface.elevation(up, 1.0) + kEyeHeight);
}

void Wardens::place(const std::vector<dvec3>& posts, std::vector<Occluder> occluders) {
    m_occluders = std::move(occluders);
    m_wardens.clear();
    for (const dvec3& post : posts) m_wardens.push_back({post, onGround(post), {}, Warden::Mode::Watching, false});
    reset();
}

void Wardens::reset() {
    std::erase_if(m_wardens, [](const Warden& w) { return w.kind != Warden::Kind::Guard; });
    m_bounty = 0.0;
    for (Warden& w : m_wardens) {
        w.position = onGround(w.post);
        const TangentFrame t = tangentFrame(glm::normalize(w.post));
        w.facing = t.north;
        w.mode = Warden::Mode::Watching;
        w.sees = false;
    }
    m_noticed = m_waking = m_grace = 0.0;
    m_level = 0;
    m_seen = false;
}

bool Wardens::clearLine(const dvec3& from, const dvec3& to) const {
    const dvec3 along = to - from;
    for (int i = 1; i < 8; ++i) { // the ground itself
        const dvec3 p = from + along * (i / 8.0);
        const f64 radius = glm::length(p);
        if (radius < m_surface.desc().radius + m_surface.elevation(p / radius, 1.0)) return false;
    }
    for (const Occluder& o : m_occluders) {
        const dvec3 up = glm::normalize(o.base);
        const dvec3 a = level(from - o.base, up), b = level(to - o.base, up);
        const bool fromInside = glm::length(a) < o.radius, toInside = glm::length(b) < o.radius;
        if (fromInside && toInside) continue; // both within the same walls
        const dvec3 ab = b - a;
        const f64 length = glm::dot(ab, ab);
        const f64 s = length > 0.0 ? glm::clamp(-glm::dot(a, ab) / length, 0.0, 1.0) : 0.0;
        if (glm::length(a + ab * s) >= o.radius) continue;
        if (glm::dot(from + along * s - o.base, up) < o.height) return false;
    }
    return true;
}

void Wardens::send(Warden::Kind kind, const dvec3& around, f64 distance, f64 bearing) {
    const dvec3 up = glm::normalize(around);
    const TangentFrame here = tangentFrame(up);
    const dvec3 out = here.north * std::cos(bearing) + here.east * std::sin(bearing);
    Warden w;
    w.position = onGround(around + out * distance);
    if (kind == Warden::Kind::Air) w.position += up * kAirHeight;
    w.post = w.position;
    w.facing = -out;
    w.mode = Warden::Mode::Chasing;
    w.kind = kind;
    m_wardens.push_back(w);
}

// Sends and recalls those that are not guards.
void Wardens::reinforce(const Rules& rules, const dvec3& eye, bool exposed, bool inOrbit, f64 seconds) {
    const Tuning& t = m_content.tuning;
    const i64 heat = rules.state().heat.level;
    const HeatLevel* level = heat > 0 && heat <= static_cast<i64>(m_content.heat.size())
                                 ? &m_content.heat[static_cast<size_t>(heat - 1)]
                                 : nullptr;
    const auto count = [&](Warden::Kind kind) {
        return std::count_if(m_wardens.begin(), m_wardens.end(), [&](const Warden& w) { return w.kind == kind; });
    };
    if (!level)
        std::erase_if(m_wardens,
                      [](const Warden& w) { return w.kind == Warden::Kind::Drone || w.kind == Warden::Kind::Air; });
    else {
        for (i64 n = count(Warden::Kind::Drone); n < level->drones; ++n)
            send(Warden::Kind::Drone, m_lastSeen, kSentFrom, 2.4 * static_cast<f64>(n + 1));
        if (level->air && count(Warden::Kind::Air) == 0) send(Warden::Kind::Air, m_lastSeen, 2.0 * kSentFrom, 0.0);
    }

    if (rules.hunter().empty() || inOrbit) {
        std::erase_if(m_wardens, [](const Warden& w) { return w.kind == Warden::Kind::Bounty; });
        m_bounty = 0.0;
        return;
    }
    if (count(Warden::Kind::Bounty) == 0) {
        if (exposed) m_bounty += seconds;
        if (m_bounty >= t.hunterEvery) send(Warden::Kind::Bounty, eye, t.hunterDistance, m_time), m_bounty = 0.0;
    } else {
        // Shut in the ship, or far enough ahead, and they give up until next time.
        std::erase_if(m_wardens, [&](const Warden& w) {
            return w.kind == Warden::Kind::Bounty && (!exposed || glm::distance(w.position, eye) > kShaken);
        });
    }
}

bool Wardens::canSee(const Warden& w, const dvec3& eye) const {
    const Tuning& t = m_content.tuning;
    const dvec3 to = eye - w.position;
    const f64 distance = glm::length(to);
    if (w.kind == Warden::Kind::Air) return distance <= t.airSight && clearLine(w.position, eye);
    if (distance > t.wardenSight) return false;
    if (distance > t.wardenNotice) { // further off, only what is ahead of it
        const dvec3 flat = level(to, glm::normalize(w.position));
        const f64 length = glm::length(flat);
        if (length > 0.0 && glm::dot(flat / length, w.facing) < std::cos(glm::radians(t.wardenHalfAngle))) return false;
    }
    return clearLine(w.position, eye);
}

f64 Wardens::suspicion() const {
    return m_content.tuning.wardenDetect > 0.0 ? std::min(1.0, m_noticed / m_content.tuning.wardenDetect) : 0.0;
}

void Wardens::update(Rules& rules, const dvec3& eye, bool exposed, bool inOrbit, f64 seconds, bool flying) {
    const Tuning& t = m_content.tuning;
    m_time += seconds;
    m_seen = false;
    m_grace = std::max(0.0, m_grace - seconds);
    for (Warden& w : m_wardens) {
        // A bounty hunter answers to nobody: what it sees raises no alarm. Only the air hunter sees a ship.
        const bool visible = exposed || (flying && !inOrbit && w.kind == Warden::Kind::Air);
        w.sees = m_grace <= 0.0 && w.kind != Warden::Kind::Bounty && visible && canSee(w, eye);
        m_seen = m_seen || w.sees;
    }

    m_noticed = m_seen ? m_noticed + seconds : std::max(0.0, m_noticed - seconds);
    if (m_seen && m_noticed >= t.wardenDetect) rules.alarm(1);

    i64 heat = rules.state().heat.level;
    // Where they head: where the player was last seen, or where the alarm went off.
    if (heat > m_level) {
        m_lastSeen = eye;
        m_waking = t.wardenWake;
    } else if (m_seen && heat > 0) {
        m_lastSeen = eye;
    }
    m_level = heat;
    m_waking = std::max(0.0, m_waking - seconds);
    reinforce(rules, eye, exposed, inOrbit, seconds);

    const f64 speed = heat > 0 && heat <= static_cast<i64>(m_content.heat.size())
                          ? m_content.heat[static_cast<size_t>(heat - 1)].speed
                          : 0.0;
    bool caught = false, ambushed = false;
    for (Warden& w : m_wardens) {
        const dvec3 up = glm::normalize(w.position);
        if (w.kind != Warden::Kind::Guard) {
            const bool bounty = w.kind == Warden::Kind::Bounty;
            const bool air = w.kind == Warden::Kind::Air;
            dvec3 goal = bounty ? eye : m_lastSeen;
            // Arrived and nothing there: circle and look.
            if (!bounty && !w.sees && glm::length(level(goal - w.position, up)) < kSearchRadius * 1.5) {
                const TangentFrame here = tangentFrame(glm::normalize(goal));
                const f64 angle = m_time * 0.4 + static_cast<f64>(&w - m_wardens.data()) * 2.1;
                goal += (here.north * std::cos(angle) + here.east * std::sin(angle)) * kSearchRadius;
            }
            const dvec3 way = level(goal - w.position, up);
            const f64 distance = glm::length(way);
            if (distance > 0.3) {
                w.facing = way / distance;
                const f64 pace = bounty ? t.hunterSpeed : air ? t.airSpeed : speed;
                w.position = onGround(w.position + w.facing * std::min(distance, pace * seconds));
                if (air) w.position += up * kAirHeight;
            }
            const bool reached =
                exposed && !air && glm::length(level(eye - w.position, up)) <= t.wardenCatch && clearLine(w.position, eye);
            (bounty ? ambushed : caught) |= reached;
            continue;
        }
        const bool called = heat > 0 && glm::distance(w.post, m_lastSeen) <= kAnswerRange;
        const bool home = glm::length(level(w.post - w.position, up)) < 0.5;
        w.mode = called ? Warden::Mode::Chasing : home ? Warden::Mode::Watching : Warden::Mode::Returning;
        if (w.mode == Warden::Mode::Watching) {
            const TangentFrame here = tangentFrame(up);
            const f64 angle = kSweep * std::sin(m_time * 6.283185307179586 / kSweepPeriod);
            w.facing = glm::angleAxis(angle, up) * here.north;
            continue;
        }
        const dvec3 goal = called ? m_lastSeen : w.post;
        const dvec3 way = level(goal - w.position, up);
        const f64 distance = glm::length(way);
        if (distance > 0.3) w.facing = way / distance;
        if (!called || m_waking <= 0.0) {
            const f64 pace = called ? speed : t.wardenReturn;
            if (distance > 0.3) w.position = onGround(w.position + w.facing * std::min(distance, pace * seconds));
        }
        if (called && exposed && m_waking <= 0.0 && glm::length(level(eye - w.position, up)) <= t.wardenCatch &&
            clearLine(w.position, eye))
            caught = true;
    }

    if (ambushed) {
        rules.ambushed();
        std::erase_if(m_wardens, [](const Warden& w) { return w.kind == Warden::Kind::Bounty; });
    }
    if (caught) {
        rules.caught();
        reset();
        // The player is left where they were, usually beside a post: without this they are seen again at once.
        m_grace = kGrace;
        return;
    }
    heat = rules.state().heat.level;
    if (heat <= 0) return;
    Pursuit p;
    p.seen = m_seen;
    p.inCover = !exposed || std::none_of(m_wardens.begin(), m_wardens.end(), [&](const Warden& w) {
                    return glm::distance(w.position, eye) < t.wardenSight && clearLine(w.position, eye);
                });
    p.inOrbit = inOrbit;
    p.distanceFromLastSeen = glm::distance(eye, m_lastSeen);
    rules.updatePursuit(p, seconds);
    m_level = rules.state().heat.level;
}

} // namespace exo::gameplay
