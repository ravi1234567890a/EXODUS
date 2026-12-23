#pragma once
// What the player hears: decides from the game's state which recordings play, and how loud. It has no device or
// window code, so it is tested with a Mixer alone.
#include "audio/mixer.h"
#include "core/types.h"

#include <array>
#include <optional>
#include <string>

namespace exo::game {

// The part of the game's state that can be heard.
struct Heard {
    bool onFoot = false;
    bool grounded = true;  // on foot
    bool running = false;  // on foot
    dvec3 feet{0.0};       // on foot
    f64 throttle = 0.0;    // flying, -1..1
    bool boost = false;    // flying
    f64 speed = 0.0;       // flying, m/s
    f64 air = 1.0;         // density around the player, 0 (space) to 1 (ground)
    bool engineOn = false; // someone is at the ship's controls
    bool scanning = false;
};

class Soundscape {
public:
    static constexpr f64 kWalkStride = 1.6, kRunStride = 2.4; // metres between footsteps
    static constexpr f64 kScanInterval = 0.45;                // seconds between scanner beeps

    // Reads <assetDirectory>/sounds/<name>.wav. A missing file only leaves that sound out, with a warning.
    void load(const std::string& assetDirectory);
    // For tests: stands in for a loaded file.
    void set(const std::string& name, std::vector<f32> samples);

    void update(const Heard& heard, f64 delta);
    void scanned();   // a scan finished
    void collected(); // something was picked up

    [[nodiscard]] audio::Mixer& mixer() { return m_mixer; }
    [[nodiscard]] u32 footsteps() const { return m_footsteps; }

private:
    enum Name { Wind, EngineHum, EngineWhine, Step1, Step2, Step3, Scan, Collect, Count };
    static const char* fileName(int name);
    void play(Name name, f32 gain = 1.0f, f32 pitch = 1.0f);
    void loop(Name name, f64 gain, f64 pitch = 1.0);

    audio::Mixer m_mixer;
    std::array<std::optional<audio::SoundId>, Count> m_sounds{};
    dvec3 m_feet{0.0};
    bool m_hadFeet = false;
    f64 m_walked = 0.0, m_untilBeep = 0.0;
    u32 m_footsteps = 0;
};

} // namespace exo::game
