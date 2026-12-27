#pragma once
// What the player hears: decides from the game's state which recordings play, and how loud. It has no device or
// window code, so it is tested with a Mixer alone.
#include "audio/mixer.h"
#include "core/types.h"

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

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
    bool riding = false;   // on the hover bike
    // The ship, for the noises it makes as it is flown. Only while at its controls.
    bool piloting = false;
    bool landed = false, gearDown = false;
    f64 hull = 1.0;        // 0..1
    f64 climb = 0.0;       // m/s, up positive
    dvec3 ship{0.0};
    // Where the player is, for the sounds of the place.
    f64 life = 0.0;        // 0..1: birds and insects nearby; 0 without any, or high above the ground
    f64 barren = 0.0;      // 0..1: near the ground of a dry world with air
    f64 sun = 1.0;         // sine of the sun's height: 1 overhead, negative at night
    bool scanning = false;
    // Animals close by: 0 none, towards 1 the nearer.
    f64 herd = 0.0, hunter = 0.0;
    // What the music follows.
    bool title = false, wanted = false;
    bool vacuum = false;  // no air at all here
    f64 outpost = 0.0;    // 0..1: close to a place with machinery running
    f64 station = 0.0;    // 0..1: close to the station
    f64 passing = 0.0;    // 0..1: a craft going by
};

class Soundscape {
public:
    static constexpr f64 kWalkStride = 1.6, kRunStride = 2.4; // metres between footsteps
    static constexpr f64 kScanInterval = 0.45;                // seconds between scanner beeps
    // Seconds of quiet: before the first piece of music of a game, and between pieces.
    static constexpr f64 kFirstQuiet = 20.0, kQuiet = 120.0;
    static constexpr f64 kHerdCalls = 9.0, kHunterCalls = 7.0; // seconds between calls, give or take

    // Reads <assetDirectory>/sounds/<name>.wav. A missing file only leaves that sound out, with a warning.
    void load(const std::string& assetDirectory);
    // For tests: stands in for a loaded file.
    void set(const std::string& name, std::vector<f32> samples);

    void update(const Heard& heard, f64 delta);
    void scanned();   // a scan finished
    void collected(); // something was picked up
    void alarm();     // a Warden has seen the player
    void radio();     // someone calls on the radio
    void menuMoved();
    void menuChosen();
    // Recordings of people speaking: assets/voice/<id>.wav for each radio line that has one. Before playing anything.
    void loadVoices(const std::string& assetDirectory, const std::vector<std::string>& ids);
    void speak(const std::string& id); // nothing without a recording

    [[nodiscard]] audio::Mixer& mixer() { return m_mixer; }
    [[nodiscard]] u32 footsteps() const { return m_footsteps; }

private:
    enum Name {
        Wind, EngineHum, EngineWhine, Step1, Step2, Step3, Scan, Collect,
        Touchdown, Crash, Gear, BikeMotor, Birds, Insects, DesertWind, WardenAlert, Radio,
        MusicSpace, MusicCalm, MusicTension, MenuMove, MenuSelect, Elk1, Elk2, Growl,
        Suit, Outpost, Station, Signal, Flyby, Count
    };
    static const char* fileName(int name);
    void play(Name name, f32 gain = 1.0f, f32 pitch = 1.0f);
    void loop(Name name, f64 gain, f64 pitch = 1.0);

    audio::Mixer m_mixer;
    std::map<std::string, audio::SoundId> m_voices;
    std::array<std::optional<audio::SoundId>, Count> m_sounds{};
    void shipNoises(const Heard& heard);
    void creatureCalls(const Heard& heard, f64 delta);
    void score(const Heard& heard, f64 delta); // the music
    f64 m_untilMusic = kFirstQuiet, m_untilHerd = 2.0, m_untilHunter = 0.0;
    u32 m_calls = 0;

    Heard m_last; // the frame before, to hear what changed
    dvec3 m_feet{0.0};
    bool m_hadFeet = false;
    f64 m_walked = 0.0, m_untilBeep = 0.0, m_untilRadio = 4.0;
    bool m_flew = false; // a craft was close the frame before
    u32 m_footsteps = 0;
};

} // namespace exo::game
