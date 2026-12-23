// Drives the real engine through a real window: resizing, minimising, full screen, vsync and shader reload. One sphere
// sits in the middle of the view, so every picture can be judged: it must be round, centred and of a known height.
//
// Usage: exodus_window_tests SHADER_DIRECTORY FLAT_COLOUR_SHADER OUTPUT_DIRECTORY [--no-window-manager]
// The shaders are copied next to the program first, because the reload tests damage them.
#include "app/application.h"
#include "core/file.h"
#include "image_compare.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <deque>
#include <filesystem>
#include <iostream>

using namespace exo;
namespace fs = std::filesystem;

namespace {

constexpr uvec2 kSize{640, 400};
constexpr f64 kSphereDistance = 6.0;
constexpr f32 kFov = 0.8f;

class Scenarios final : public Application {
public:
    Scenarios(fs::path flatShader, fs::path output, bool windowManager)
        : Application("EXODUS window tests"), m_flat(std::move(flatShader)), m_output(std::move(output)),
          m_windowManager(windowManager) {}
    int failures = 0;
    bool finished = false;

private:
    // A step acts once and then waits until `done`. Rendering continues meanwhile.
    struct Step {
        std::string name;
        std::function<void()> act;
        std::function<bool()> done;
    };

    void check(bool ok, const std::string& what) {
        std::cout << (ok ? "  ok    " : "  FAIL  ") << what << std::endl;
        failures += !ok;
    }
    void step(std::string name, std::function<void()> act, std::function<bool()> done = [] { return true; }) {
        m_steps.push_back({std::move(name), std::move(act), std::move(done)});
    }
    void section(const std::string& name) {
        step(name, [name] { std::cout << name << std::endl; });
    }
    void rendersFrames(u32 n) {
        step(
            "render " + std::to_string(n) + " frames", [this] { m_mark = device->frameNumber(); },
            [this, n] { return device->frameNumber() >= m_mark + n; });
    }
    void press(SDL_Scancode key) {
        step("press a key", [key] {
            SDL_Event e{};
            e.type = SDL_EVENT_KEY_DOWN;
            e.key.scancode = key;
            e.key.down = true;
            SDL_PushEvent(&e);
            e.type = SDL_EVENT_KEY_UP;
            e.key.down = false;
            SDL_PushEvent(&e);
        });
        rendersFrames(2);
    }
    void resize(uvec2 size) {
        step(
            "resize to " + std::to_string(size.x) + "x" + std::to_string(size.y),
            [this, size] { SDL_SetWindowSize(window->sdl(), static_cast<int>(size.x), static_cast<int>(size.y)); },
            [this, size] { return window->framebufferSize() == size; });
        rendersFrames(3);
    }
    void capture(const std::string& name, std::function<void(const test::Image&)> judge) {
        const std::string path = (m_output / (name + ".png")).string();
        step(
            "capture " + name,
            [this, path] {
                fs::remove(path);
                renderer->requestScreenshot(path);
            },
            [path] { return fs::exists(path); });
        step("judge " + name, [this, name, path, judge = std::move(judge)] {
            auto image = test::loadPng(path);
            if (!image) return check(false, image.error());
            judge(*image);
        });
    }

    // Round, centred, and as tall as the field of view says. Catches a stretched, offset or stale picture.
    void checkSphere(const test::Image& image, const std::string& when) {
        const uvec2 expected = window->framebufferSize();
        check(image.size == expected, std::format("{}: the picture is {}x{}, the window {}x{}", when, image.size.x,
                                                  image.size.y, expected.x, expected.y));
        uvec2 low = image.size, high{0};
        for (u32 y = 0; y < image.size.y; ++y)
            for (u32 x = 0; x < image.size.x; ++x)
                if (const u8* p = image.at(x, y); p[0] + p[1] + p[2] > 60) {
                    low = glm::min(low, uvec2(x, y));
                    high = glm::max(high, uvec2(x + 1, y + 1));
                }
        if (high.x <= low.x) return check(false, when + ": nothing was drawn");
        const vec2 extent(high - low), centre = vec2(high + low) * 0.5f, middle = vec2(image.size) * 0.5f;
        // A unit sphere at distance d covers the half-angle asin(1/d).
        const f64 height = std::tan(std::asin(1.0 / kSphereDistance)) / std::tan(kFov / 2.0) * image.size.y;
        check(std::abs(extent.x - extent.y) <= 2.0f && std::abs(extent.y - height) <= 3.0 &&
                  glm::all(glm::lessThanEqual(glm::abs(centre - middle), vec2(1.5f))),
              std::format("{}: the sphere measures {}x{} at {},{}; expected {:.0f} at {},{}", when, extent.x, extent.y,
                          centre.x, centre.y, height, middle.x, middle.y));
    }
    void checkSameAsFirst(const test::Image& image, const std::string& when) {
        auto d = test::compareImages(m_first, image);
        if (!d) return check(false, when + ": " + d.error());
        check(d->pass, when + ": as at the start; " + d->describe());
    }

    Status onStart() override {
        m_frame = frames.create({});
        // Pictures are compared with ones taken at other times. Anti-aliasing shifts every frame a little differently, so
        // edges would differ; it has its own test among the GPU tests.
        renderer->settings.antiAliasing = false;
        auto mesh = renderer->meshes().add(render::makeSphere(1.0f, 64, 128));
        if (!mesh) return Error{mesh.error()};
        m_mesh = *mesh;
        MaterialDef m;
        m.baseColor = vec3(0.6f);
        m_material = renderer->addMaterial(m);
        plan();
        return Ok{};
    }

    void onRender(render::RenderScene& scene) override {
        scene.camera.frame = m_frame;
        scene.camera.position = dvec3(0.0, 0.0, kSphereDistance);
        scene.camera.verticalFov = kFov;
        scene.sunDirection = glm::normalize(vec3(0.5f, 0.6f, 0.7f));
        scene.ambientLuminance = vec3(4000.0f);
        render::MeshInstance i;
        i.mesh = m_mesh;
        i.material = m_material;
        scene.instances.push_back(i);
    }

    void plan() {
        const fs::path tonemap = fs::path(executableDirectory()) / "shaders" / "tonemap.comp.spv";

        section("start");
        // The overlay takes the keyboard while the pointer is over it.
        step("move the pointer away", [this] {
            SDL_WarpMouseInWindow(window->sdl(), static_cast<float>(kSize.x - 5), static_cast<float>(kSize.y - 5));
        });
        rendersFrames(5);
        press(SDL_SCANCODE_F1); // hides the overlay
        capture("start", [this](const test::Image& i) {
            m_first = i;
            checkSphere(i, "start");
        });

        section("resize");
        for (const uvec2 size : {uvec2(1000, 400), uvec2(300, 640), uvec2(1111, 733)}) {
            resize(size);
            const std::string name = std::format("resized-{}x{}", size.x, size.y);
            capture(name, [this, name](const test::Image& i) { checkSphere(i, name); });
        }
        // As when dragging a window's edge: a new size every frame, without waiting for any to take effect.
        for (int i = 0; i < 60; ++i)
            step("drag", [this, i] { SDL_SetWindowSize(window->sdl(), 200 + i * 37 % 900, 150 + i * 53 % 600); });
        resize(kSize);
        capture("after-resizing", [this](const test::Image& i) { checkSameAsFirst(i, "after 60 quick resizes"); });

        section("minimise");
        if (m_windowManager) {
            step(
                "minimise", [this] { SDL_MinimizeWindow(window->sdl()); },
                [this] { return (SDL_GetWindowFlags(window->sdl()) & SDL_WINDOW_MINIMIZED) != 0; });
            step(
                "stay minimised",
                [this] {
                    m_mark = device->frameNumber();
                    m_updates = 0;
                    m_since = Clock::now();
                },
                [this] { return m_updates >= 30; });
            step(
                "restore",
                [this] {
                    const f64 ms = millisecondsSince(m_since);
                    check(device->frameNumber() == m_mark, "nothing is rendered while minimised");
                    check(ms > 200.0, std::format("the program idles while minimised: 30 updates took {:.0f} ms", ms));
                    SDL_RestoreWindow(window->sdl());
                },
                [this] { return (SDL_GetWindowFlags(window->sdl()) & SDL_WINDOW_MINIMIZED) == 0; });
            step("size after restoring", [] {}, [this] { return window->framebufferSize() == kSize; });
            rendersFrames(3);
            capture("restored", [this](const test::Image& i) { checkSameAsFirst(i, "after minimising"); });
        } else {
            step("skip", [] { std::cout << "  SKIPPED: minimising needs a window manager" << std::endl; });
        }

        section("full screen and vsync");
        if (m_windowManager) {
            step(
                "enter full screen", [this] { window->setFullscreen(true); },
                [this] {
                    const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(SDL_GetDisplayForWindow(window->sdl()));
                    return mode &&
                           window->framebufferSize() == uvec2(static_cast<u32>(mode->w), static_cast<u32>(mode->h));
                });
            rendersFrames(3);
            capture("full-screen", [this](const test::Image& i) { checkSphere(i, "full screen"); });
            step(
                "leave full screen", [this] { window->setFullscreen(false); },
                [this] { return window->framebufferSize() == kSize; });
            rendersFrames(3);
            capture("windowed-again", [this](const test::Image& i) { checkSameAsFirst(i, "after full screen"); });
        } else {
            step("skip", [] { std::cout << "  SKIPPED: full screen needs a window manager" << std::endl; });
        }
        for (const bool vsync : {true, false}) {
            step("vsync", [this, vsync] { device->setVsync(vsync); });
            rendersFrames(3);
        }
        capture("after-vsync", [this](const test::Image& i) { checkSameAsFirst(i, "after switching vsync"); });

        section("shader reload");
        step("keep a copy", [this, tonemap] { m_original = *readFile(tonemap.string()); });
        press(SDL_SCANCODE_F5);
        capture("reload-unchanged",
                [this](const test::Image& i) { checkSameAsFirst(i, "reload with nothing changed"); });
        step("change the shader", [this, tonemap] { replace(tonemap, *readFile(m_flat.string())); });
        press(SDL_SCANCODE_F5);
        capture("reload-changed", [this](const test::Image& i) {
            const auto isFlat = [](const test::Image& image) {
                for (size_t p = 0; p < image.rgba.size(); p += 4)
                    if (image.rgba[p] != 255 || image.rgba[p + 1] != 0 || image.rgba[p + 2] != 255) return false;
                return true;
            };
            check(isFlat(i), "a changed shader takes effect");
        });
        step("restore the shader", [this, tonemap] { replace(tonemap, m_original); });
        press(SDL_SCANCODE_F5);
        capture("reload-restored",
                [this](const test::Image& i) { checkSameAsFirst(i, "the original shader is back"); });

        // What F5 finds while the shader compiler is still writing, or after it failed.
        const auto damaged = [&](const std::string& what, std::function<void()> damage) {
            step(what, std::move(damage));
            press(SDL_SCANCODE_F5);
            capture("reload-" + what, [this, what](const test::Image& i) {
                checkSameAsFirst(i, "shader file " + what + ": the old shader stays");
            });
        };
        damaged("cut-short",
                [this, tonemap] { replace(tonemap, std::vector<u8>(m_original.begin(), m_original.begin() + 1000)); });
        damaged("empty", [this, tonemap] { replace(tonemap, {}); });
        damaged("missing", [tonemap] { fs::remove(tonemap); });
        damaged("restored-after-damage", [this, tonemap] { replace(tonemap, m_original); });

        step("end", [this] {
            finished = true;
            requestExit();
        });
    }

    // File systems may store times too coarsely to tell two quick writes apart.
    void replace(const fs::path& path, const std::vector<u8>& bytes) {
        if (Status s = writeFileAtomic(path.string(), std::span<const u8>(bytes)); !s) check(false, s.error());
        m_fileTime += std::chrono::seconds(2);
        fs::last_write_time(path, m_fileTime);
    }

    void onUpdate(f64, f64) override {
        ++m_updates;
        while (!m_steps.empty()) {
            if (!m_acted) {
                m_acted = true;
                m_stepStart = Clock::now();
                if (m_steps.front().act) m_steps.front().act();
                return; // look at the result in a later frame
            }
            if (!m_steps.front().done()) {
                if (millisecondsSince(m_stepStart) > 20000.0) {
                    const uvec2 size = window->framebufferSize();
                    check(false, std::format("'{}' did not finish within 20 s (window {}x{}, frame {})",
                                             m_steps.front().name, size.x, size.y, device->frameNumber()));
                    requestExit();
                }
                return;
            }
            m_steps.pop_front();
            m_acted = false;
        }
    }

    fs::path m_flat, m_output;
    bool m_windowManager;
    std::deque<Step> m_steps;
    bool m_acted = false;
    Clock::time_point m_stepStart, m_since;
    u64 m_mark = 0;
    u32 m_updates = 0;
    test::Image m_first;
    std::vector<u8> m_original;
    fs::file_time_type m_fileTime = fs::file_time_type::clock::now();
    FrameId m_frame;
    render::MeshHandle m_mesh;
    render::MaterialHandle m_material;
};

} // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::cerr << "usage: exodus_window_tests SHADER_DIRECTORY FLAT_COLOUR_SHADER OUTPUT_DIRECTORY"
                     " [--no-window-manager]\n";
        return 2;
    }
    const fs::path shaders = fs::path(executableDirectory()) / "shaders";
    std::error_code ec;
    if (fs::equivalent(shaders, argv[1], ec)) {
        std::cerr << "refusing to damage the build's own shaders\n";
        return 2;
    }
    fs::remove_all(shaders);
    fs::copy(argv[1], shaders, fs::copy_options::recursive);
    fs::create_directories(argv[3]);

    const bool windowManager = argc < 5 || std::string_view(argv[4]) != "--no-window-manager";
    Scenarios scenarios(argv[2], argv[3], windowManager);
    char program[] = "exodus_window_tests", size[] = "--size", value[] = "640x400", vsync[] = "--no-vsync",
         validation[] = "--validation";
    char* options[] = {program, size, value, vsync, validation};
    const int code = scenarios.run(5, options);
    if (!scenarios.finished) std::cout << "the scenarios did not run to the end\n";
    std::cout << scenarios.failures << " checks failed; program exit code " << code << std::endl;
    return code != 0 || scenarios.failures != 0 || !scenarios.finished;
}
