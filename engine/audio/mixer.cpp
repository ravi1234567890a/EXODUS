#include "audio/mixer.h"

#include <algorithm>
#include <cmath>

namespace exo::audio {
namespace {
constexpr f32 kSmoothing = 0.0005f; // share of the way to a loop's new gain per sample: about 40 ms

f32 sampleAt(const std::vector<f32>& samples, f64 at, bool looping) {
    const size_t i = static_cast<size_t>(at);
    const f32 t = static_cast<f32>(at - static_cast<f64>(i));
    const size_t next = i + 1 < samples.size() ? i + 1 : looping ? 0 : i;
    return samples[i] + (samples[next] - samples[i]) * t;
}
} // namespace

SoundId Mixer::add(std::vector<f32> samples) {
    const std::scoped_lock lock(m_mutex);
    m_sounds.push_back(std::move(samples));
    return static_cast<SoundId>(m_sounds.size() - 1);
}

void Mixer::play(SoundId sound, f32 gain, f32 pitch) {
    const std::scoped_lock lock(m_mutex);
    if (sound >= m_sounds.size() || m_sounds[sound].empty() || pitch <= 0.0f) return;
    if (m_shots.size() >= kMaxShots) m_shots.erase(m_shots.begin());
    m_shots.push_back({sound, 0.0, gain, pitch, gain});
}

void Mixer::setLoop(SoundId sound, f32 gain, f32 pitch) {
    const std::scoped_lock lock(m_mutex);
    if (sound >= m_sounds.size() || m_sounds[sound].empty()) return;
    auto loop = std::find_if(m_loops.begin(), m_loops.end(), [&](const Voice& v) { return v.sound == sound; });
    if (loop == m_loops.end()) loop = m_loops.insert(m_loops.end(), Voice{.sound = sound});
    loop->target = gain;
    loop->pitch = std::max(pitch, 0.01f);
}

void Mixer::setVolume(f32 volume) {
    const std::scoped_lock lock(m_mutex);
    m_volume = std::clamp(volume, 0.0f, 1.0f);
}

void Mixer::mix(std::span<f32> out) {
    const std::scoped_lock lock(m_mutex);
    std::fill(out.begin(), out.end(), 0.0f);
    for (Voice& v : m_shots) {
        const std::vector<f32>& samples = m_sounds[v.sound];
        for (size_t i = 0; i < out.size() && v.at < static_cast<f64>(samples.size()); ++i, v.at += v.pitch)
            out[i] += sampleAt(samples, v.at, false) * v.gain;
    }
    std::erase_if(m_shots, [&](const Voice& v) { return v.at >= static_cast<f64>(m_sounds[v.sound].size()); });
    for (Voice& v : m_loops) {
        const std::vector<f32>& samples = m_sounds[v.sound];
        const f64 length = static_cast<f64>(samples.size());
        for (f32& o : out) {
            v.gain += (v.target - v.gain) * kSmoothing;
            o += sampleAt(samples, v.at, true) * v.gain;
            v.at = std::fmod(v.at + v.pitch, length);
        }
    }
    for (f32& o : out) o = std::clamp(o * m_volume, -1.0f, 1.0f);
}

} // namespace exo::audio
