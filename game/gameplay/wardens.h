#pragma once
// The machines that guard the wrecks: what they see, where they go and when they catch the player. Heat rises only when
// one of them sees the player (or an alarm goes off in the data); the rules say what it takes to lose it. Their
// positions are not saved: loading puts them back on their posts.
#include "gameplay/content.h"
#include "gameplay/rules.h"
#include "world/planet.h"

#include <vector>

namespace exo::gameplay {

// Something solid enough to hide behind: an upright cylinder, planet surface frame.
struct Occluder {
    dvec3 base{0.0};
    f64 radius = 0.0, height = 0.0;
};

struct Warden {
    enum class Mode { Watching, Chasing, Returning };
    dvec3 post{0.0};     // planet surface frame, on the ground
    dvec3 position{0.0}; // its eye
    dvec3 facing{0.0};   // level, unit
    Mode mode = Mode::Watching;
    bool sees = false;
};

class Wardens {
public:
    static constexpr f64 kEyeHeight = 2.0;   // metres above the ground
    static constexpr f64 kAnswerRange = 600.0; // a warden joins a chase this near its post

    // `content` and `surface` must outlive this.
    Wardens(const Content& content, const PlanetSurface& surface) : m_content(content), m_surface(surface) {}

    void place(const std::vector<dvec3>& posts, std::vector<Occluder> occluders);
    // Back to the posts, with nothing noticed.
    void reset();

    // `eye` is the player's. `exposed` is false in the ship or with the free camera: then nothing sees or catches.
    void update(Rules& rules, const dvec3& eye, bool exposed, bool inOrbit, f64 seconds);

    [[nodiscard]] const std::vector<Warden>& all() const { return m_wardens; }
    [[nodiscard]] bool seen() const { return m_seen; }
    // 0..1: how close an unnoticed player is to setting off the alarm.
    [[nodiscard]] f64 suspicion() const;
    [[nodiscard]] bool canSee(const Warden& w, const dvec3& eye) const;

private:
    [[nodiscard]] bool clearLine(const dvec3& from, const dvec3& to) const;
    [[nodiscard]] dvec3 onGround(const dvec3& p) const; // a warden's eye over `p`

    const Content& m_content;
    const PlanetSurface& m_surface;
    std::vector<Warden> m_wardens;
    std::vector<Occluder> m_occluders;
    dvec3 m_lastSeen{0.0};
    f64 m_noticed = 0.0; // seconds in view
    f64 m_waking = 0.0;  // seconds before a new alarm sets them moving
    f64 m_time = 0.0;
    i64 m_level = 0; // Heat as of the last step
    bool m_seen = false;
};

} // namespace exo::gameplay
