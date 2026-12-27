#pragma once
// The speakers, through SDL3: plays what a Mixer produces.
#include "audio/mixer.h"
#include "core/result.h"

#include <memory>
#include <string>

namespace exo::audio {

// A WAV file as mono samples at kSampleRate, ready for Mixer::add.
[[nodiscard]] Result<std::vector<f32>> loadWav(const std::string& path);

class AudioOutput : NonCopyable {
public:
    // Fails where there is no sound device. `mixer` must outlive the output.
    static Result<std::unique_ptr<AudioOutput>> open(Mixer& mixer);
    ~AudioOutput();

private:
    struct Device;
    explicit AudioOutput(std::unique_ptr<Device> device);
    std::unique_ptr<Device> m_device;
};

} // namespace exo::audio
