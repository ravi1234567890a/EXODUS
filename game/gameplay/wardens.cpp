#include "gameplay/wardens.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/quaternion.hpp>

namespace exo::gameplay {
namespace {
constexpr f64 kSweep = 1.2;       // radians either side that a watching warden turns through
constexpr f64 kSweepPeriod = 8.0; // seconds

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
    for (Warden& w : m_wardens) {
        w.position = onGround(w.post);
        const TangentFrame t = tangentFrame(glm::normalize(w.post));
        w.facing = t.north;
        w.mode = Warden::Mode::Watching;
        w.sees = false;
    }
    m_noticed = m_waking = 0.0;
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

bool Wardens::canSee(const Warden& w, const dvec3& eye) const {
    const Tuning& t = m_content.tuning;
    const dvec3 to = eye - w.position;
    const f64 distance = glm::length(to);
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

void Wardens::update(Rules& rules, const dvec3& eye, bool exposed, bool inOrbit, f64 seconds) {
    const Tuning& t = m_content.tuning;
    m_time += seconds;
    m_seen = false;
    for (Warden& w : m_wardens) {
        w.sees = exposed && canSee(w, eye);
        m_seen = m_seen || w.sees;
    }

    m_noticed = m_seen ? m_noticed + seconds : std::max(0.0, m_noticed - seconds);
    if (m_seen && m_noticed >= t.wardenDetect) rules.alarm(1);

    const i64 heat = rules.state().heat.level;
    // Where they head: where the player was last seen, or where the alarm went off.
    if (heat > m_level) {
        m_lastSeen = eye;
        m_waking = t.wardenWake;
    } else if (m_seen && heat > 0) {
        m_lastSeen = eye;
    }
    m_level = heat;
    m_waking = std::max(0.0, m_waking - seconds);

    const f64 speed = heat > 0 && heat <= static_cast<i64>(m_content.heat.size())
                          ? m_content.heat[static_cast<size_t>(heat - 1)].speed
                          : 0.0;
    bool caught = false;
    for (Warden& w : m_wardens) {
        const dvec3 up = glm::normalize(w.position);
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

    if (caught) {
        rules.caught();
        reset();
        return;
    }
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
