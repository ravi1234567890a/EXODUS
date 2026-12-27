#include "soundscape.h"

#include "audio/output.h"
#include "core/log.h"

#include <algorithm>
#include <cmath>

namespace exo::game {

const char* Soundscape::fileName(int name) {
    static constexpr const char* kNames[] = {"wind",       "engine_hum", "engine_whine", "footstep_1",
                                             "footstep_2", "footstep_3", "scan",         "collect",
                                             "touchdown",  "crash",      "gear",         "bike_motor",
                                             "birds",      "insects",    "desert_wind",  "warden_alert", "radio",
                                             "music_space", "music_calm", "music_tension", "menu_move",
                                             "menu_select", "elk_1",      "elk_2",         "growl",
                                             "suit",       "outpost",    "station",      "signal",       "flyby"};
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
    // The bike has a motor of its own, which rises with its speed.
    const f64 pace = std::clamp(heard.speed / 45.0, 0.0, 1.0);
    loop(BikeMotor, heard.riding ? 0.35 + 0.55 * pace : 0.0, 0.75 + 0.7 * pace);

    // The place: birds while the sun is up, insects after dark, changing over around sunrise and sunset.
    // Flying drowns them out, and without air nothing carries.
    const f64 day = std::clamp((heard.sun + 0.05) / 0.2, 0.0, 1.0);
    const f64 quiet = heard.piloting && !heard.landed ? 0.0 : heard.riding ? 1.0 - 0.7 * pace : 1.0;
    const f64 air = std::clamp(heard.air, 0.0, 1.0);
    loop(Birds, air * quiet * heard.life * day);
    loop(Insects, air * quiet * heard.life * (1.0 - day));
    loop(DesertWind, air * quiet * heard.barren);

    // Where there is no air nothing outside is heard: what is left is the suit, and through the ground and the hull
    // whatever hums close by.
    loop(Suit, heard.vacuum && heard.onFoot ? 0.6 : 0.0, heard.running ? 1.2 : 1.0);
    loop(Outpost, heard.outpost * (heard.vacuum ? 0.3 : 1.0) * (heard.piloting && !heard.landed ? 0.0 : 1.0));
    loop(Station, heard.station * 0.8);
    // Now and then, near the station, somebody on the radio.
    m_untilRadio = heard.station > 0.2 ? m_untilRadio - delta : 4.0;
    if (m_untilRadio <= 0.0) {
        play(Signal, static_cast<f32>(0.3 + 0.3 * heard.station));
        m_untilRadio = 11.0;
    }
    // Once for each craft that comes close, if there is air to carry it.
    const bool near = heard.passing > (m_flew ? 0.15 : 0.45) && !heard.vacuum;
    if (near && !m_flew) play(Flyby, static_cast<f32>(0.4 + 0.5 * heard.passing));
    m_flew = near;

    shipNoises(heard);
    creatureCalls(heard, delta);
    score(heard, delta);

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

void Soundscape::shipNoises(const Heard& heard) {
    // Only what changes under the player's hands: loading a game or arriving somewhere moves the ship, and is silent.
    const bool same = heard.piloting && m_last.piloting && glm::distance(heard.ship, m_last.ship) < 50.0;
    if (same) {
        if (heard.gearDown != m_last.gearDown) play(Gear);
        // Louder the faster it was coming down.
        if (heard.landed && !m_last.landed)
            play(Touchdown, static_cast<f32>(std::clamp(0.4 - 0.1 * m_last.climb, 0.4, 1.0)));
        if (heard.hull < m_last.hull - 0.005)
            play(Crash, static_cast<f32>(std::clamp(0.4 + 2.0 * (m_last.hull - heard.hull), 0.4, 1.0)));
    }
    m_last = heard;
}

void Soundscape::creatureCalls(const Heard& heard, f64 delta) {
    m_untilHerd = std::max(0.0, m_untilHerd - delta);
    if (heard.herd > 0.0 && m_untilHerd <= 0.0) {
        // Never twice alike: the two calls in turn, at different pitches and after different waits.
        play(m_calls % 2 == 0 ? Elk1 : Elk2, static_cast<f32>(heard.herd), 0.9f + 0.05f * static_cast<f32>(m_calls % 5));
        m_untilHerd = kHerdCalls + static_cast<f64>(m_calls % 4) * 2.0;
        ++m_calls;
    }
    m_untilHunter = std::max(0.0, m_untilHunter - delta);
    if (heard.hunter > 0.0 && m_untilHunter <= 0.0) {
        play(Growl, static_cast<f32>(heard.hunter), 0.85f);
        m_untilHunter = kHunterCalls;
    }
}

void Soundscape::score(const Heard& heard, f64 delta) {
    const bool space = heard.title || (!heard.onFoot && !heard.riding && heard.air < 0.3);
    const Name mood = heard.wanted ? MusicTension : space ? MusicSpace : MusicCalm;
    if (!m_sounds[mood]) return;
    const bool playing = m_mixer.musicPlaying();
    const bool tense = playing && m_sounds[MusicTension] && m_mixer.music() == *m_sounds[MusicTension];
    if (heard.wanted) {
        if (!tense) m_mixer.playMusic(*m_sounds[MusicTension]); // at once, and again for as long as it lasts
        m_untilMusic = kQuiet * 0.5;
    } else if (tense) {
        m_mixer.fadeMusic();
    } else if (!playing) {
        m_untilMusic -= delta;
        if (heard.title || m_untilMusic <= 0.0) {
            m_mixer.playMusic(*m_sounds[mood]);
            m_untilMusic = kQuiet;
        }
    }
}

void Soundscape::menuMoved() {
    if (m_sounds[MenuMove]) m_mixer.playInterface(*m_sounds[MenuMove]);
}

void Soundscape::menuChosen() {
    if (m_sounds[MenuSelect]) m_mixer.playInterface(*m_sounds[MenuSelect]);
}

void Soundscape::scanned() { play(Scan, 1.0f, 1.3f); }

void Soundscape::collected() { play(Collect); }

void Soundscape::alarm() { play(WardenAlert); }

void Soundscape::radio() { play(Radio); }

void Soundscape::loadVoices(const std::string& assetDirectory, const std::vector<std::string>& ids) {
    for (const std::string& id : ids)
        if (auto samples = audio::loadWav(assetDirectory + "/voice/" + id + ".wav"))
            m_voices.emplace(id, m_mixer.add(std::move(*samples)));
}

void Soundscape::speak(const std::string& id) {
    if (const auto found = m_voices.find(id); found != m_voices.end()) m_mixer.play(found->second);
}

} // namespace exo::game
