#pragma once
// The weight in the camera: a dip on landing, a shake on hard knocks, a wider view on boost, and a short move between
// the cockpit, the saddle and one's own feet instead of a cut. Decided from what Heard says changed. No renderer
// code, and every motion is worked out from elapsed time, so it is the same at any frame rate.
#include "core/types.h"
#include "render/camera.h"
#include "sound/soundscape.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace exo::game {

class CameraFeel {
public:
    static constexpr f64 kBlendSeconds = 0.8; // moving from one seat to another
    static constexpr f64 kBlendReach = 60.0;  // metres; further is a teleport, and is cut to
    static constexpr f64 kBoostWiden = 8.0;   // degrees
    static constexpr f64 kSpring = 9.0;       // how quickly the dip recovers, 1/s
    static constexpr f64 kShake = 0.035;      // radians at the hardest knock

    // Changes `view`, the camera as the game placed it. `strength` is the player's setting, 0..1; at 0 nothing is
    // added at all. `up` is away from the ground.
    void apply(render::Camera& view, const Heard& heard, const dvec3& up, f64 delta, f64 strength) {
        const Seat seat = heard.riding ? Seat::Bike : heard.piloting ? Seat::Ship : heard.onFoot ? Seat::Foot : Seat::None;
        const bool changed = seat != m_seat;
        knocks(heard, changed);

        // The dip: a critically damped spring, solved exactly.
        const f64 pull = m_speed + kSpring * m_dip;
        const f64 decay = std::exp(-kSpring * delta);
        m_dip = (m_dip + pull * delta) * decay;
        m_speed = (m_speed - kSpring * pull * delta) * decay;
        m_time += delta;
        m_trauma = std::max(0.0, m_trauma - 1.4 * delta);
        const f64 boosting = heard.piloting && heard.boost && !heard.landed ? kBoostWiden : 0.0;
        m_widen += (boosting - m_widen) * (1.0 - std::exp(-4.0 * delta));

        if (strength <= 0.0) {
            m_blend = 1.0;
        } else if (changed && seat != Seat::None && m_seat != Seat::None && view.frame == m_shown.frame &&
                   glm::distance(view.position, m_shown.position) < kBlendReach) {
            m_from = m_shown;
            m_blend = 0.0;
        }
        m_seat = seat;

        if (strength > 0.0) {
            view.position += up * (m_dip * strength);
            const f64 shake = m_trauma * m_trauma * kShake * strength;
            if (shake > 0.0) {
                const dvec3 turn(shake * std::sin(m_time * 71.0), shake * std::sin(m_time * 53.0 + 2.0),
                                 shake * std::sin(m_time * 43.0 + 4.0));
                view.orientation = glm::normalize(view.orientation * dquat(turn));
            }
            view.verticalFov += static_cast<f32>(glm::radians(m_widen * strength));
        }
        if (m_blend < 1.0) {
            m_blend = view.frame == m_from.frame ? std::min(1.0, m_blend + delta / kBlendSeconds) : 1.0;
            const f64 t = m_blend * m_blend * (3.0 - 2.0 * m_blend);
            view.position = glm::mix(m_from.position, view.position, t);
            view.orientation = glm::slerp(m_from.orientation, view.orientation, t);
        }
        m_shown = view;
    }

    [[nodiscard]] f64 dip() const { return m_dip; } // metres, down is negative

private:
    enum class Seat { None, Foot, Ship, Bike };

    // Sets the spring and the shake going from what happened since the last frame.
    void knocks(const Heard& heard, bool changedSeat) {
        const f64 height = heard.onFoot ? glm::length(heard.feet) : 0.0;
        if (!changedSeat && heard.piloting && glm::distance(heard.ship, m_last.ship) < 50.0) {
            if (heard.landed && !m_last.landed) {
                const f64 fall = std::max(0.0, -m_last.climb); // m/s
                m_speed -= std::min(0.8 + 0.5 * fall, 5.0);
                m_trauma = std::min(1.0, m_trauma + 0.2 + 0.08 * fall);
            }
            if (heard.hull < m_last.hull - 0.005)
                m_trauma = std::min(1.0, m_trauma + 0.4 + 2.0 * (m_last.hull - heard.hull));
        }
        if (heard.onFoot) {
            // From the top of a jump or a fall to where it ends.
            if (changedSeat || heard.grounded) {
                const f64 fell = m_peak - height;
                if (!changedSeat && !m_last.grounded && fell > 0.2 && fell < 50.0)
                    m_speed -= std::min(0.6 * std::sqrt(fell) + 0.2, 3.0);
                m_peak = height;
            } else {
                m_peak = std::max(m_peak, height);
            }
        }
        m_last = heard;
    }

    Seat m_seat = Seat::None;
    Heard m_last;
    render::Camera m_shown, m_from;
    f64 m_dip = 0.0, m_speed = 0.0, m_trauma = 0.0, m_widen = 0.0, m_time = 0.0, m_peak = 0.0, m_blend = 1.0;
};

} // namespace exo::game
