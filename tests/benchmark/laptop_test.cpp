// "EXODUS Test": what a person without development tools runs on the target machine. It opens full screen, measures a
// few fixed scenes, and leaves one zip file with a report and pictures. It asks nothing and sends nothing.
//
// Options: --quick (short, windowed, no dialogs; for automated runs), --output DIR
#include "app/application.h"
#include "core/file.h"
#include "world_benchmark.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <map>

#if defined(_MSC_VER)
#include <intrin.h>
#elif defined(__x86_64__)
#include <cpuid.h>
#endif

using namespace exo;
namespace fs = std::filesystem;

namespace {

std::string processorName() {
    u32 words[12] = {};
    for (u32 i = 0; i < 3; ++i) {
#if defined(_MSC_VER)
        __cpuid(reinterpret_cast<int*>(words + i * 4), static_cast<int>(0x80000002u + i));
#elif defined(__x86_64__)
        __get_cpuid(0x80000002u + i, &words[i * 4], &words[i * 4 + 1], &words[i * 4 + 2], &words[i * 4 + 3]);
#endif
    }
    char text[49] = {};
    std::memcpy(text, words, 48);
    return text;
}

std::string powerState() {
    int percent = -1;
    switch (SDL_GetPowerInfo(nullptr, &percent)) {
    case SDL_POWERSTATE_ON_BATTERY: return std::format("ON BATTERY ({} %): results will be low", percent);
    case SDL_POWERSTATE_CHARGING: return std::format("plugged in, charging ({} %)", percent);
    case SDL_POWERSTATE_CHARGED: return "plugged in, charged";
    case SDL_POWERSTATE_NO_BATTERY: return "no battery";
    default: return "unknown";
    }
}

struct Scene {
    const char* name;
    const char* what;
    bool vsync;
};
constexpr Scene kScenes[] = {
    {"materials", "14 spheres, 2 materials: a light load", false},
    {"objects", "20,000 small objects: cost of converting, uploading and culling them", false},
    {"triangles", "10 million triangles: about what terrain needs near the ground", false},
    {"close-up", "one sphere filling the screen: cost of shading every pixel", false},
    {"vsync", "the light scene in step with the display", true},
};

class LaptopTest final : public Application {
public:
    LaptopTest(fs::path output, bool quick) : Application("EXODUS Test"), m_output(std::move(output)), m_quick(quick) {}
    bool finished = false;
    std::string report;

private:
    Status onStart() override {
        if (!m_quick) window->setFullscreen(true);
        m_frame = frames.create({});
        const auto mesh = [&](f32 radius, u32 rings, u32 segments) -> render::MeshHandle {
            auto m = renderer->meshes().add(render::makeSphere(radius, rings, segments));
            if (!m) {
                LOG_ERROR("test", "{}", m.error());
                return {};
            }
            return *m;
        };
        m_smooth = mesh(0.8f, 48, 96);
        m_coarse = mesh(0.8f, 6, 12);
        if (!m_smooth || !m_coarse) return Error{"cannot create the test meshes"};
        for (int i = 0; i < 14; ++i) {
            MaterialDef m;
            m.baseColor = i >= 7 ? vec3(1.0f, 0.71f, 0.29f) : vec3(0.5f, 0.08f, 0.05f);
            m.metallic = i >= 7 ? 1.0f : 0.0f;
            m.roughness = 0.05f + 0.95f * static_cast<f32>(i % 7) / 6.0f;
            m_materials.push_back(renderer->addMaterial(m));
        }
        const gpu::DeviceCaps& c = device->caps();
        const auto yes = [](bool b) { return b ? "yes" : "no"; };
        report += std::format("graphics card: {}\ndriver: {}\nVulkan: {}.{}\nsoftware renderer: {}\ndiscrete: {}\n"
                              "dedicated memory: {} MiB\nray query: {}\nray tracing pipeline: {}\nmesh shaders: {}\n"
                              "async compute queue: {}\ntransfer queue: {}\nGPU timing: {}\n",
                              c.name, c.driver, VK_API_VERSION_MAJOR(c.apiVersion), VK_API_VERSION_MINOR(c.apiVersion),
                              yes(c.software), yes(c.discrete), c.deviceLocalBytes >> 20, yes(c.rayQuery),
                              yes(c.rayTracingPipeline), yes(c.meshShader), yes(c.asyncComputeQueue),
                              yes(c.transferQueue), yes(c.timestampPeriodNs > 0));
        report += std::format("processor: {}\nlogical cores: {}\nmemory: {} MiB\npower: {}\n", processorName(),
                              SDL_GetNumLogicalCPUCores(), SDL_GetSystemRAM(), powerState());
        if (const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(SDL_GetDisplayForWindow(window->sdl())))
            report += std::format("display: {}x{} at {:.0f} Hz, scale {:.2f}\n", mode->w, mode->h, mode->refresh_rate,
                                  SDL_GetWindowDisplayScale(window->sdl()));
        SDL_Event hideOverlay{};
        hideOverlay.type = SDL_EVENT_KEY_DOWN;
        hideOverlay.key.scancode = SDL_SCANCODE_F1;
        hideOverlay.key.down = true;
        SDL_PushEvent(&hideOverlay);
        begin(0);
        return Ok{};
    }

    void begin(size_t scene) {
        m_scene = scene;
        m_warm = false;
        m_start = Clock::now();
        device->setVsync(kScenes[scene].vsync);
        std::cout << "Scene " << scene + 1 << " of " << std::size(kScenes) << ": " << kScenes[scene].what << std::endl;
    }

    void onUpdate(f64, f64) override {
        const f64 frameMs = millisecondsSince(m_last);
        m_last = Clock::now();
        if (m_pictureTaken) { // of the last frame; now the next scene may begin
            m_pictureTaken = false;
            if (m_scene + 1 < std::size(kScenes)) return begin(m_scene + 1);
            finished = true;
            return requestExit();
        }
        const f64 elapsed = millisecondsSince(m_start);
        if (!m_warm) {
            if (elapsed < (m_quick ? 300.0 : 2000.0)) return;
            m_warm = true;
            m_stats = FrameStats{};
            m_passes.clear();
            m_gpuFrames = 0;
            m_start = Clock::now();
            return;
        }
        m_stats.add(frameMs);
        ++m_gpuFrames;
        for (const auto& t : device->gpuTimings()) m_passes[t.name] += t.milliseconds;
        if (elapsed < (m_quick ? 500.0 : 6000.0)) return;
        finishScene();
        m_pictureTaken = true;
    }

    void finishScene() {
        const Scene& scene = kScenes[m_scene];
        const FrameSummary s = m_stats.summarize();
        const uvec2 size = window->framebufferSize();
        const auto memory = device->memoryUse();
        report += std::format("\n[{}] {}\n{}x{}, {} frames\n", scene.name, scene.what, size.x, size.y, s.frames);
        report += std::format("frame: average {:.2f} ms ({:.0f} fps), median {:.2f}, 99% {:.2f}, worst {:.2f}, "
                              "1% low {:.0f} fps\n",
                              s.averageMs, s.averageFps, s.medianMs, s.p99Ms, s.maxMs, s.onePercentLowFps);
        f64 total = 0.0;
        std::string passes;
        for (const auto& [name, sum] : m_passes) {
            total += sum / m_gpuFrames;
            passes += std::format("  {:<22} {:.3f} ms\n", name, sum / m_gpuFrames);
        }
        report += std::format("graphics card: {:.2f} ms per frame\n{}", total, passes);
        report += std::format("graphics memory: {} of {} MiB\n", memory.used >> 20, memory.budget >> 20);
        // One frame more than was measured, so that saving the picture can't disturb the numbers.
        renderer->requestScreenshot((m_output / (std::string(scene.name) + ".png")).string());
        save();
    }

    void save() {
        // Written after every scene: if a later one crashes, the earlier results survive.
        if (Status s = writeFileAtomic((m_output / "report.txt").string(), report); !s)
            LOG_ERROR("test", "{}", s.error());
    }

    void onRender(render::RenderScene& scene) override {
        scene.camera.frame = m_frame;
        scene.camera.verticalFov = glm::radians(50.0f);
        scene.sunDirection = glm::normalize(vec3(0.5f, 0.6f, 0.7f));
        scene.ambientLuminance = vec3(2500.0f, 3000.0f, 4000.0f);
        const auto add = [&](render::MeshHandle mesh, size_t material, const dvec3& position) {
            render::MeshInstance i;
            i.mesh = mesh;
            i.material = m_materials[material % m_materials.size()];
            i.position = position;
            scene.instances.push_back(i);
        };
        const std::string_view name = kScenes[m_scene].name;
        if (name == "close-up") {
            scene.camera.position = dvec3(0.0, 0.0, 0.9);
            add(m_smooth, 3, dvec3(0.0));
        } else if (name == "objects" || name == "triangles") {
            const bool many = name == "objects";
            const int columns = many ? 200 : 48, rows = many ? 100 : 23;
            scene.camera.position = dvec3(0.0, 0.0, many ? 215.0 : 50.0);
            for (int y = 0; y < rows; ++y)
                for (int x = 0; x < columns; ++x)
                    add(many ? m_coarse : m_smooth, static_cast<size_t>(x + y),
                        dvec3((x - (columns - 1) * 0.5) * 1.65, (y - (rows - 1) * 0.5) * 1.65, 0.0));
        } else {
            scene.camera.position = dvec3(0.0, 1.2, 13.0);
            for (int i = 0; i < 14; ++i)
                add(m_smooth, static_cast<size_t>(i), dvec3((i % 7 - 3) * 2.0, i >= 7 ? 2.2 : 0.2, 0.0));
        }
    }

    fs::path m_output;
    bool m_quick;
    FrameId m_frame;
    render::MeshHandle m_smooth, m_coarse;
    std::vector<render::MaterialHandle> m_materials;
    size_t m_scene = 0;
    bool m_warm = false, m_pictureTaken = false;
    Clock::time_point m_start, m_last = Clock::now();
    FrameStats m_stats;
    std::map<std::string, f64> m_passes;
    u32 m_gpuFrames = 0;
};

// The log names folders inside the user's profile. Nobody needs those to read the results.
std::string withoutFolders(std::string text, const std::vector<std::string>& folders) {
    for (const std::string& folder : folders)
        for (size_t at = 0; !folder.empty() && (at = text.find(folder, at)) != std::string::npos;)
            text.replace(at, folder.size(), "~");
    return text;
}

void say(bool quick, SDL_MessageBoxFlags kind, const std::string& text) {
    std::cout << text << std::endl;
    if (!quick) SDL_ShowSimpleMessageBox(kind, "EXODUS Test", text.c_str(), nullptr);
}

} // namespace

int main(int argc, char** argv) {
    bool quick = false;
    const fs::path here = executableDirectory();
    fs::path output = here / "EXODUS results";
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--quick")
            quick = true;
        else if (arg == "--output" && i + 1 < argc)
            output = argv[++i];
        else {
            std::cerr << "usage: EXODUS-Test [--quick] [--output DIR]\n";
            return 2;
        }
    }
    if (!fs::exists(here / "shaders")) {
        say(quick, SDL_MESSAGEBOX_ERROR,
            "The program can't find its files. Right-click the downloaded zip, choose \"Extract All\", and start "
            "EXODUS-Test from the new folder.");
        return 1;
    }
    std::error_code ec;
    fs::remove_all(output, ec);
    fs::create_directories(output, ec);
    if (ec) {
        say(quick, SDL_MESSAGEBOX_ERROR,
            "The program can't write to its own folder. Move the folder to the desktop and try again.");
        return 1;
    }

    std::cout << "EXODUS Test. This takes about a minute; please leave the laptop alone until it says it is done.\n";
    LaptopTest test(output, quick);
    test.report = std::format("EXODUS Test {}\n", __DATE__);
    std::string world;
    if (!quick) {
        std::cout << "Measuring the processor" << std::endl;
        world = bench::measureWorld();
    }
    char program[] = "EXODUS-Test", vsync[] = "--no-vsync";
    char* options[] = {program, vsync};
    const int code = test.run(2, options);
    const bool ok = code == 0 && test.finished;

    std::string report = test.report;
    report += std::format("\nfinished: {}\n", ok ? "yes" : "NO");
    if (!world.empty()) report += "\n[processor]\n" + world;
    const std::string data = userDataDirectory();
    if (auto log = readTextFile(data + "/logs/EXODUS Test.log")) report += "\n[log]\n" + *log;
    const char* profile = std::getenv("USERPROFILE");
    report = withoutFolders(std::move(report), {output.string(), here.string(), data, profile ? profile : ""});
    if (Status s = writeFileAtomic((output / "report.txt").string(), report); !s) {
        say(quick, SDL_MESSAGEBOX_ERROR, "The results could not be saved: " + s.error());
        return 1;
    }

    fs::path deliverable = output;
#ifdef _WIN32
    // Windows has included tar, which can write zip files, since 2018.
    const fs::path zip = here / "EXODUS results.zip";
    fs::remove(zip, ec);
    const std::string command = "tar -a -c -f \"" + zip.string() + "\" -C \"" + here.string() + "\" \"EXODUS results\"";
    if (!quick && std::system(("\"" + command + "\"").c_str()) == 0 && fs::exists(zip)) deliverable = zip;
#endif
    say(quick, ok ? SDL_MESSAGEBOX_INFORMATION : SDL_MESSAGEBOX_WARNING,
        std::format("{}\n\nPlease send this back:\n{}",
                    ok ? "Done, thank you!" : "The test stopped early. The results so far still help.",
                    deliverable.filename().string()));
    if (!quick) SDL_OpenURL(("file:///" + here.generic_string()).c_str());
    return ok ? 0 : 1;
}
