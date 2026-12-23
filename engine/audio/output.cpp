#include "audio/output.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>

namespace exo::audio {
namespace {
constexpr SDL_AudioSpec kSpec{SDL_AUDIO_F32, 1, static_cast<int>(kSampleRate)};

void SDLCALL feed(void* user, SDL_AudioStream* stream, int needed, int /*total*/) {
    std::array<f32, 512> block{};
    for (int left = needed / static_cast<int>(sizeof(f32)); left > 0; left -= static_cast<int>(block.size())) {
        const size_t count = std::min(block.size(), static_cast<size_t>(left));
        static_cast<Mixer*>(user)->mix(std::span(block.data(), count));
        SDL_PutAudioStreamData(stream, block.data(), static_cast<int>(count * sizeof(f32)));
    }
}
} // namespace

Result<std::vector<f32>> loadWav(const std::string& path) {
    SDL_AudioSpec spec{};
    Uint8* data = nullptr;
    Uint32 length = 0;
    if (!SDL_LoadWAV(path.c_str(), &spec, &data, &length)) return Error{path + ": " + SDL_GetError()};
    Uint8* converted = nullptr;
    int bytes = 0;
    const bool ok = SDL_ConvertAudioSamples(&spec, data, static_cast<int>(length), &kSpec, &converted, &bytes);
    SDL_free(data);
    if (!ok) return Error{path + ": " + SDL_GetError()};
    const f32* samples = reinterpret_cast<const f32*>(converted);
    std::vector<f32> out(samples, samples + bytes / static_cast<int>(sizeof(f32)));
    SDL_free(converted);
    return out;
}

struct AudioOutput::Device {
    SDL_AudioStream* stream = nullptr;
};

AudioOutput::AudioOutput(std::unique_ptr<Device> device) : m_device(std::move(device)) {}

Result<std::unique_ptr<AudioOutput>> AudioOutput::open(Mixer& mixer) {
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return Error{std::string("SDL audio: ") + SDL_GetError()};
    auto device = std::make_unique<Device>();
    device->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &kSpec, feed, &mixer);
    if (!device->stream || !SDL_ResumeAudioStreamDevice(device->stream)) {
        const std::string why = SDL_GetError();
        if (device->stream) SDL_DestroyAudioStream(device->stream);
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return Error{"SDL audio: " + why};
    }
    return std::unique_ptr<AudioOutput>(new AudioOutput(std::move(device)));
}

AudioOutput::~AudioOutput() {
    SDL_DestroyAudioStream(m_device->stream); // waits for a running callback
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

} // namespace exo::audio
