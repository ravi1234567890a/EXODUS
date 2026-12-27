#pragma once
// Mixes sounds into one mono stream. It knows nothing about devices, so it can be tested anywhere; AudioOutput
// (output.h) feeds it to the speakers.
#include "core/types.h"

#include <mutex>
#include <span>
#include <vector>

namespace exo::audio {

inline constexpr u32 kSampleRate = 48000;

using SoundId = u32;

class Mixer : NonCopyable {
public:
    static constexpr size_t kMaxShots = 32; // the oldest is dropped beyond this

    // Mono samples at kSampleRate. Add every sound before playing any.
    SoundId add(std::vector<f32> samples);

    // Plays once. `pitch` is the playback speed.
    void play(SoundId sound, f32 gain = 1.0f, f32 pitch = 1.0f);
    // Plays once, as a sound of the menu: heard even while everything else is paused.
    void playInterface(SoundId sound, f32 gain = 1.0f);
    // Holds every sound but the menu's where it is.
    void setPaused(bool paused);
    // Music, one piece at a time: fades in and plays once. fadeMusic() fades it away.
    void playMusic(SoundId sound);
    void fadeMusic();
    void setMusicVolume(f32 volume); // on top of the volume of everything
    [[nodiscard]] bool musicPlaying();
    [[nodiscard]] SoundId music(); // the piece playing, or the last one played
    // A sound that repeats for ever. It starts silent; gain changes are smoothed, so they do not click.
    void setLoop(SoundId sound, f32 gain, f32 pitch = 1.0f);
    void setVolume(f32 volume);

    // Fills `out` with the next samples, from any thread.
    void mix(std::span<f32> out);

private:
    struct Voice {
        SoundId sound = 0;
        f64 at = 0.0; // samples
        f32 gain = 0.0f, pitch = 1.0f;
        f32 target = 0.0f; // loops and music
        bool interface = false;
    };

    std::mutex m_mutex;
    std::vector<std::vector<f32>> m_sounds;
    std::vector<Voice> m_shots, m_loops;
    f32 m_volume = 1.0f, m_musicVolume = 1.0f;
    Voice m_music;
    bool m_musicPlaying = false, m_paused = false;
};

} // namespace exo::audio
