#include "soundscape.h"

#include "audio/output.h"
#include "core/log.h"

#include <algorithm>
#include <cmath>

namespace exo::game {

const char* Soundscape::fileName(int name) {
    static constexpr const char* kNames[] = {"wind",       "engine_hum", "engine_whine", "footstep_1",
                                             "footstep_2", "footstep_3", "scan",         "collect"};
    static_assert(std::size(kNames) == Count);
    return kNames[name];
}

void Soundscape::load(const std::string& assetDirectory) {
    for (int i = 0; i < Count; ++i) {
        auto samples = audio::loadWav(assetDirectory + "/sounds/" + fileName(i) + ".wav");
        if (samples)
            set(fileName(i), std::move(*samples));
        else
            LOG_WARN("sound", "{} (tools/assets/sounds.py writes it)", samples.error());
    }
}

void Soundscape::set(const std::string& name, std::vector<f32> samples) {
    for (int i = 0; i < Count; ++i)
        if (name == fileName(i)) m_sounds[static_cast<size_t>(i)] = m_mixer.add(std::move(samples));
}

void Soundscape::play(Name name, f32 gain, f32 pitch) {
    if (m_sounds[name]) m_mixer.play(*m_sounds[name], gain, pitch);
}

void Soundscape::loop(Name name, f64 gain, f64 pitch) {
    if (m_sounds[name]) m_mixer.setLoop(*m_sounds[name], static_cast<f32>(gain), static_cast<f32>(pitch));
}

void Soundscape::update(const Heard& heard, f64 delta) {
    // Wind: a breeze on the ground, rising with speed, and nothing without air.
    const f64 rush = heard.onFoot ? 0.0 : std::clamp(heard.speed / 250.0, 0.0, 1.0);
    loop(Wind, std::clamp(heard.air, 0.0, 1.0) * (0.35 + 0.9 * rush), 1.0 + 0.5 * rush);

    const f64 push = std::clamp(std::abs(heard.throttle) + (heard.boost ? 0.5 : 0.0), 0.0, 1.5);
    loop(EngineHum, heard.engineOn ? 0.5 + 0.3 * push : 0.0, 0.8 + 0.25 * push);
    loop(EngineWhine, heard.engineOn ? 0.7 * push : 0.0, 0.7 + 0.5 * push);

    // Footsteps follow the ground covered. A jump of several metres is the player being moved, not walking.
    const f64 moved = heard.onFoot && m_hadFeet ? glm::distance(heard.feet, m_feet) : 0.0;
    m_feet = heard.feet;
    m_hadFeet = heard.onFoot;
    if (!heard.onFoot || !heard.grounded || moved > 3.0)
        m_walked = 0.0;
    else
        m_walked += moved;
    const f64 stride = heard.running ? kRunStride : kWalkStride;
    if (m_walked >= stride) {
        m_walked = std::fmod(m_walked, stride);
        // The three recordings in turn, each a little higher or lower, so that steps do not sound stamped out.
        play(static_cast<Name>(Step1 + m_footsteps % 3), heard.running ? 0.9f : 0.6f,
             0.93f + 0.035f * static_cast<f32>(m_footsteps % 5));
        ++m_footsteps;
    }

    m_untilBeep = heard.scanning ? m_untilBeep - delta : 0.0;
    if (heard.scanning && m_untilBeep <= 0.0) {
        play(Scan, 0.5f);
        m_untilBeep = kScanInterval;
    }
}

void Soundscape::scanned() { play(Scan, 1.0f, 1.3f); }

void Soundscape::collected() { play(Collect); }

} // namespace exo::game
