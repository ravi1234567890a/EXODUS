#include "audio/output.h"
#include "sound/soundscape.h"

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>

using namespace exo;

namespace {

std::vector<f32> mixed(audio::Mixer& mixer, size_t count) {
    std::vector<f32> out(count);
    mixer.mix(out);
    return out;
}

f32 loudest(const std::vector<f32>& samples) {
    f32 peak = 0.0f;
    for (const f32 s : samples) peak = std::max(peak, std::abs(s));
    return peak;
}

} // namespace

TEST_CASE("a sound plays once, at its gain and speed") {
    audio::Mixer mixer;
    const audio::SoundId id = mixer.add(std::vector<f32>(100, 0.5f));
    mixer.play(id, 0.5f, 2.0f);
    const auto out = mixed(mixer, 80);
    CHECK(out[0] == doctest::Approx(0.25f));
    CHECK(out[49] == doctest::Approx(0.25f));
    CHECK(out[50] == 0.0f);
    CHECK(loudest(mixed(mixer, 80)) == 0.0f);
    mixer.play(id + 1); // no such sound: ignored
    CHECK(loudest(mixed(mixer, 80)) == 0.0f);
}

TEST_CASE("a loop fades to its gain, repeats and fades away again") {
    audio::Mixer mixer;
    const audio::SoundId id = mixer.add(std::vector<f32>(100, 1.0f));
    mixer.setLoop(id, 0.5f);
    CHECK(mixed(mixer, 1)[0] < 0.01f);
    CHECK(mixed(mixer, 48000).back() == doctest::Approx(0.5f).epsilon(0.001));
    mixer.setLoop(id, 0.0f);
    CHECK(mixed(mixer, 48000).back() == doctest::Approx(0.0f));
}

TEST_CASE("many sounds together stay within range, and the volume scales them") {
    audio::Mixer mixer;
    const audio::SoundId id = mixer.add(std::vector<f32>(10, 1.0f));
    for (int i = 0; i < 100; ++i) mixer.play(id);
    CHECK(mixed(mixer, 1)[0] == 1.0f);
    mixer.setVolume(0.0f);
    CHECK(mixed(mixer, 1)[0] == 0.0f);
}

TEST_CASE("footsteps follow the ground covered") {
    game::Soundscape sound;
    game::Heard heard;
    heard.onFoot = true;
    for (int i = 0; i <= 100; ++i) { // 10 m at a walk
        heard.feet.x = 0.1 * i;
        sound.update(heard, 0.02);
    }
    CHECK(sound.footsteps() == 6);
    heard.grounded = false;
    heard.feet.x += 2.0;
    sound.update(heard, 0.02);
    CHECK(sound.footsteps() == 6); // none in the air
    heard.grounded = true;
    heard.feet.x += 500.0;
    sound.update(heard, 0.02);
    CHECK(sound.footsteps() == 6); // being moved is not walking
}

TEST_CASE("the engine is heard only at the controls, and there is no wind without air") {
    game::Soundscape sound;
    sound.set("engine_hum", std::vector<f32>(1000, 0.2f));
    sound.set("wind", std::vector<f32>(1000, 0.2f));
    game::Heard heard;
    heard.onFoot = true;
    heard.air = 0.0;
    sound.update(heard, 0.02);
    CHECK(loudest(mixed(sound.mixer(), 48000)) == 0.0f);
    heard.onFoot = false;
    heard.engineOn = true;
    sound.update(heard, 0.02);
    CHECK(loudest(mixed(sound.mixer(), 48000)) > 0.05f);
}

TEST_CASE("the ship is heard touching down, but not when it is moved there") {
    game::Soundscape sound;
    sound.set("touchdown", std::vector<f32>(100, 0.5f));
    game::Heard heard;
    heard.piloting = true;
    heard.climb = -3.0;
    sound.update(heard, 0.02);
    heard.landed = true;
    sound.update(heard, 0.02);
    CHECK(loudest(mixed(sound.mixer(), 200)) > 0.3f);
    heard.landed = false;
    sound.update(heard, 0.02);
    heard.landed = true;
    heard.ship.x = 5000.0; // a loaded game
    sound.update(heard, 0.02);
    CHECK(loudest(mixed(sound.mixer(), 200)) == 0.0f);
}

TEST_CASE("birds by day, insects by night, and neither without air") {
    const auto heardWith = [](const char* name, f64 sun, f64 air) {
        game::Soundscape sound;
        sound.set(name, std::vector<f32>(1000, 0.2f));
        game::Heard heard;
        heard.life = 1.0;
        heard.sun = sun;
        heard.air = air;
        sound.update(heard, 0.02);
        return loudest(mixed(sound.mixer(), 48000)) > 0.05f;
    };
    CHECK(heardWith("birds", 0.8, 1.0));
    CHECK_FALSE(heardWith("insects", 0.8, 1.0));
    CHECK(heardWith("insects", -0.5, 1.0));
    CHECK_FALSE(heardWith("birds", -0.5, 1.0));
    CHECK_FALSE(heardWith("birds", 0.8, 0.0));
}

TEST_CASE("a WAV file is read as mono at the mixer's rate") {
    const auto path = std::filesystem::temp_directory_path() / "exodus_sound_test.wav";
    {
        std::ofstream file(path, std::ios::binary);
        const auto put = [&](u32 value, int bytes) { file.write(reinterpret_cast<const char*>(&value), bytes); };
        const u32 frames = 240, data = frames * 4; // 10 ms of 16-bit stereo at 24 kHz
        file << "RIFF";
        put(36 + data, 4);
        file << "WAVEfmt ";
        put(16, 4), put(1, 2), put(2, 2), put(24000, 4), put(24000 * 4, 4), put(4, 2), put(16, 2);
        file << "data";
        put(data, 4);
        for (u32 i = 0; i < frames * 2; ++i) put(16384, 2);
    }
    auto samples = audio::loadWav(path.string());
    std::filesystem::remove(path);
    REQUIRE(samples.ok());
    CHECK(samples->size() == doctest::Approx(480).epsilon(0.05));
    CHECK(samples->at(samples->size() / 2) == doctest::Approx(0.5f).epsilon(0.02));
    CHECK_FALSE(audio::loadWav("no/such/file.wav").ok());
}

TEST_CASE("music follows where the player is, with quiet between pieces") {
    game::Soundscape sound;
    for (const char* name : {"music_space", "music_calm", "music_tension"})
        sound.set(name, std::vector<f32>(48'000, 0.5f));
    game::Heard heard;
    heard.onFoot = true;
    sound.update(heard, 1.0);
    CHECK_FALSE(sound.mixer().musicPlaying());
    sound.update(heard, game::Soundscape::kFirstQuiet);
    CHECK(sound.mixer().musicPlaying());
    const audio::SoundId calm = sound.mixer().music();

    heard.wanted = true;
    sound.update(heard, 0.1);
    CHECK(sound.mixer().music() != calm);

    // Over: it fades away, and there is quiet before anything else.
    heard.wanted = false;
    sound.update(heard, 0.1);
    std::vector<f32> out(96'000);
    sound.mixer().mix(out);
    CHECK_FALSE(sound.mixer().musicPlaying());
    sound.update(heard, 1.0);
    CHECK_FALSE(sound.mixer().musicPlaying());
}

TEST_CASE("a paused mixer still plays the menu's sounds and nothing else") {
    audio::Mixer mixer;
    const audio::SoundId world = mixer.add(std::vector<f32>(100, 0.25f)), click = mixer.add(std::vector<f32>(100, 0.5f));
    mixer.play(world);
    mixer.setPaused(true);
    mixer.playInterface(click);
    std::vector<f32> out(10);
    mixer.mix(out);
    CHECK(out[0] == doctest::Approx(0.5f));
    std::vector<f32> rest(200); // the click runs out
    mixer.mix(rest);
    mixer.setPaused(false);
    mixer.mix(out);
    CHECK(out[0] == doctest::Approx(0.25f));
}
