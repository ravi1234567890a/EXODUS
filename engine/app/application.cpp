#include "app/application.h"

#include "assets/ktx2.h"
#include "core/file.h"
#include "core/memory.h"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <imgui.h>
#include <numeric>
#include <utility>

namespace exo {

const char* LaunchOptions::usage() {
    return "Options:\n"
           "  --headless            no window; needs --frames\n"
           "  --size WxH            window or image size\n"
           "  --frames N            stop after N frames\n"
           "  --fixed-delta S       advance S seconds per frame instead of real time\n"
           "  --screenshot FILE     save the last frame as PNG\n"
           "  --benchmark FILE      write frame times as CSV\n"
           "  --scene NAME          \"materials\" shows the renderer's material test scene\n"
           "  --no-vsync            present as fast as possible\n"
           "  --validation          Vulkan validation layers; validation errors fail the run\n";
}

Result<LaunchOptions> LaunchOptions::parse(int argc, char** argv) {
    LaunchOptions o;
    const auto number = [](std::string_view text, u32& out) {
        const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), out);
        return ec == std::errc{} && end == text.data() + text.size() && out > 0;
    };
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--headless") o.headless = true;
        else if (arg == "--validation") o.validation = true;
        else if (arg == "--no-vsync") o.noVsync = true;
        else {
            if (arg != "--size" && arg != "--frames" && arg != "--fixed-delta" && arg != "--screenshot" &&
                arg != "--benchmark" && arg != "--scene")
                return Error{"unknown option " + arg};
            if (++i >= argc) return Error{arg + " needs a value"};
            const std::string value = argv[i];
            bool ok = true;
            if (arg == "--size") {
                const auto x = value.find('x');
                ok = x != std::string::npos && number(value.substr(0, x), o.size.x) &&
                     number(value.substr(x + 1), o.size.y);
            } else if (arg == "--frames") {
                ok = number(value, o.frames);
            } else if (arg == "--fixed-delta") {
                Config c;
                c.set("v", value);
                o.fixedDelta = c.getFloat("v", -1.0);
                ok = o.fixedDelta > 0.0;
            } else if (arg == "--screenshot") {
                o.screenshot = value;
            } else if (arg == "--scene") {
                o.scene = value;
            } else {
                o.benchmark = value;
            }
            if (!ok) return Error{"bad value for " + arg + ": " + value};
        }
    }
    if ((o.headless || !o.screenshot.empty() || !o.benchmark.empty()) && o.frames == 0)
        return Error{"--headless, --screenshot and --benchmark need --frames"};
    return o;
}

int Application::run(int argc, char** argv) {
    if (argc > 1 && (std::strcmp(argv[1], "--help") == 0 || std::strcmp(argv[1], "-h") == 0)) {
        std::printf("%s\n%s", m_name.c_str(), LaunchOptions::usage());
        return 0;
    }
    int code = 0;
    if (Status s = start(argc, argv); !s) {
        LOG_ERROR("app", "{}", s.error());
        code = 1;
    } else {
        loop();
        if (m_startFailed) code = 1;
        if (Status b = writeBenchmark(); !b) {
            LOG_ERROR("app", "{}", b.error());
            code = 1;
        }
    }
    stop();
    // The device outlives stop() until here so that errors during teardown are counted too.
    if (device && device->validationErrors() > 0) {
        LOG_ERROR("app", "{} Vulkan validation errors", device->validationErrors());
        code = 1;
    }
    device.reset();
    window.reset();
    jobs.reset();
    log::shutdown();
    return code;
}

Status Application::start(int argc, char** argv) {
    auto parsed = LaunchOptions::parse(argc, argv);
    if (!parsed) return Error{parsed.error() + "\n" + LaunchOptions::usage()};
    options = *parsed;

    const std::string data = userDataDirectory();
    log::init(data + "/logs/" + m_name + ".log");
    installCrashHandler(data + "/crashes");
    LOG_INFO("app", "{} starting", m_name);
    if (auto loaded = Config::load(data + "/settings.ini")) settings = std::move(*loaded);

    jobs = std::make_unique<JobSystem>(static_cast<u32>(settings.getInt("engine.workers", 0)));
    m_size = options.size.x ? options.size
                            : uvec2(static_cast<u32>(settings.getInt("window.width", 1600)),
                                    static_cast<u32>(settings.getInt("window.height", 1000)));
    if (!options.headless) {
        WindowDesc desc;
        desc.title = m_name;
        desc.size = m_size;
        desc.fullscreen = settings.getBool("window.fullscreen", false);
        auto w = Window::create(desc);
        if (!w) return Error{w.error()};
        window = std::move(*w);
    }

    gpu::DeviceDesc gd;
    gd.window = window.get();
    gd.validation = options.validation;
    gd.vsync = !options.noVsync && settings.getBool("graphics.vsync", true);
    gd.shaderDirectory = executableDirectory() + "/shaders";
    gd.pipelineCachePath = data + "/cache/pipelines.bin";
    gd.preferredGpu = settings.getString("graphics.gpu");
    auto d = gpu::Device::create(gd);
    if (!d) return Error{d.error()};
    device = std::move(*d);
    auto r = render::Renderer::create(*device, jobs.get());
    if (!r) return Error{r.error()};
    renderer = std::move(*r);
    renderer->settings.antiAliasing = settings.getBool("graphics.anti_aliasing", true);
    renderer->settings.clouds = settings.getBool("graphics.clouds", true);
    renderer->settings.ambientOcclusion = settings.getBool("graphics.ambient_occlusion", true);
    if (window) {
        m_ui = std::make_unique<DebugUi>(*device, *window, render::Renderer::kOutputFormat);
        window->onEvent = [this](const SDL_Event& e) { m_ui->handleEvent(e); };
        renderer->setOverlay([this](render::PassContext& c) { m_ui->record(c.cmd); });
    }
    registerKtx2Loader();
    input.bind("debug.overlay", "key:F1");
    input.bind("debug.reload_shaders", "key:F5");
    input.loadBindings(settings);
    return Ok{};
}

void Application::loop() {
    auto previous = Clock::now();
    f64 accumulator = 0.0;
    u32 rendered = 0;
    bool sample = false; // the previous pass rendered a frame
    while (!m_exit) {
        profiler::beginFrame();
        const f64 frameMs = millisecondsSince(previous);
        previous = Clock::now();
        // A long stall (debugger, window drag) must not turn into a burst of simulation steps.
        const f64 delta = options.fixedDelta > 0.0 ? options.fixedDelta : std::min(frameMs * 1e-3, 0.1);
        if (std::exchange(sample, false)) {
            m_recent.add(frameMs);
            if (options.frames) m_all.add(frameMs);
        }

        input.beginFrame();
        if (window) {
            PROFILE_ZONE("events");
            window->pumpEvents(input);
            if (window->closeRequested()) break;
            input.setSuppressed(m_ui->wantsInput());
            const uvec2 now = window->framebufferSize();
            if (now.x && now.y) m_size = now;
        }
        if (input.pressed("debug.overlay")) m_showOverlay = !m_showOverlay;
        if (input.pressed("debug.reload_shaders")) device->reloadChangedShaders();

        if (m_started) {
            PROFILE_ZONE("simulate");
            for (accumulator += delta; accumulator >= kFixedStep; accumulator -= kFixedStep) onFixedUpdate(kFixedStep);
            onUpdate(delta, accumulator / kFixedStep);
        }

        gpu::CommandList* cmd = nullptr;
        {
            PROFILE_ZONE("wait for GPU");
            cmd = device->beginFrame();
        }
        if (!cmd) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10)); // minimised or resizing
            continue;
        }
        if (!m_started) {
            m_started = true;
            if (Status s = onStart(); !s) {
                LOG_ERROR("app", "{}", s.error());
                m_exit = true;
                m_startFailed = true;
            }
        }
        m_scene.clear();
        m_scene.time += delta;
        {
            PROFILE_ZONE("build scene");
            if (!m_startFailed) onRender(m_scene); // the game is only half made if it failed to start
        }
        if (m_ui) {
            m_ui->beginFrame();
            if (!m_startFailed) onHud();
            if (m_showOverlay) {
                drawOverlay();
                if (!m_startFailed) onDebugUi();
            }
        }
        ++rendered;
        sample = true;
        const bool last = options.frames && rendered >= options.frames;
        if (last && !options.screenshot.empty()) renderer->requestScreenshot(options.screenshot);
        {
            PROFILE_ZONE("record");
            renderer->render(*cmd, m_scene, m_size);
        }
        {
            PROFILE_ZONE("submit and present");
            device->endFrame();
        }
        renderer->finishScreenshots(false);
        m_workerMs = jobs->takeBusyMilliseconds();
        if (!options.benchmark.empty()) {
            const auto& t = device->gpuTimings();
            // The second half of the run, when the world has mostly streamed in. A zone or pass that did not run in a
            // frame counts as zero for that frame.
            if (rendered > options.frames / 2) {
                ++m_measured;
                for (const auto& g : t) m_passMs[g.name] += g.milliseconds;
                // These are the zones of the frame before this one: beginFrame() has not run since.
                for (const auto& z : profiler::lastFrame()) m_zoneMs[z.name] += z.durationMs;
                m_workerTotalMs += m_workerMs;
            }
            m_gpuTotals.push_back(std::accumulate(t.begin(), t.end(), 0.0,
                                                  [](f64 sum, const gpu::GpuTiming& g) { return sum + g.milliseconds; }));
        }
        if (last) m_exit = true;
    }
}

void Application::stop() {
    if (device) device->waitIdle();
    if (m_started) onStop();
    if (jobs) jobs = nullptr; // finishes queued work, which may still use the game's data
    if (window) window->onEvent = nullptr;
    m_ui.reset();
    renderer.reset();
    if (device) device->waitIdle();
}

void Application::drawOverlay() {
    ImGui::SetNextWindowPos({10, 10}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize({360, 0}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin("EXODUS (F1)")) {
        const FrameSummary s = m_recent.summarize();
        const gpu::DeviceCaps& caps = device->caps();
        ImGui::TextUnformatted(caps.name.c_str());
        if (caps.software) ImGui::TextColored({1, 0.6f, 0.2f, 1}, "Software renderer: timings are not meaningful");
        ImGui::Text("%ux%u   %.1f fps   1%% low %.1f", m_size.x, m_size.y, s.averageFps, s.onePercentLowFps);
        ImGui::Text("frame %.2f ms   99%% %.2f   max %.2f", s.averageMs, s.p99Ms, s.maxMs);
        const auto& history = m_recent.samples();
        std::vector<f32> plot;
        plot.reserve(history.size());
        for (const f64 ms : history) plot.push_back(static_cast<f32>(ms));
        ImGui::PlotLines("##frames", plot.data(), static_cast<int>(plot.size()), 0, nullptr, 0.0f, 33.3f, {-1, 40});

        if (ImGui::CollapsingHeader("GPU passes", ImGuiTreeNodeFlags_DefaultOpen))
            for (const auto& t : device->gpuTimings()) ImGui::Text("%7.3f ms  %s", t.milliseconds, t.name.c_str());
        if (ImGui::CollapsingHeader("CPU, main thread")) {
            for (const auto& z : profiler::lastFrame())
                ImGui::Text("%7.3f ms  %*s%s", z.durationMs, static_cast<int>(z.depth * 2), "", z.name);
            ImGui::Text("%7.3f ms  workers (sum)", m_workerMs);
        }
        if (ImGui::CollapsingHeader("Memory")) {
            const auto use = device->memoryUse();
            constexpr f64 mib = 1024.0 * 1024.0;
            ImGui::Text("VRAM %.0f of %.0f MiB", static_cast<f64>(use.used) / mib, static_cast<f64>(use.budget) / mib);
            ImGui::Text("RAM  %.0f MiB", static_cast<f64>(memory::processResidentBytes()) / mib);
            for (u8 t = 0; t < static_cast<u8>(MemTag::Count); ++t) {
                const auto tag = static_cast<MemTag>(t);
                if (memory::peak(tag) > 0)
                    ImGui::Text("  %-12s %7.1f MiB (peak %.1f)", std::string(memTagName(tag)).c_str(),
                                static_cast<f64>(memory::current(tag)) / mib, static_cast<f64>(memory::peak(tag)) / mib);
            }
        }
        if (ImGui::CollapsingHeader("Renderer", ImGuiTreeNodeFlags_DefaultOpen)) {
            const auto& r = renderer->stats();
            ImGui::Text("instances %u, drawn %u, %.2f M triangles submitted", r.instances, r.drawnInstances,
                        static_cast<f64>(r.submittedTriangles) * 1e-6);
            int view = static_cast<int>(renderer->settings.debugView);
            if (ImGui::Combo("view", &view, "lit\0base colour\0normal\0roughness\0metallic\0occlusion\0sun visibility\0"))
                renderer->settings.debugView = static_cast<render::DebugView>(view);
            ImGui::Checkbox("GPU culling", &renderer->settings.gpuCulling);
            ImGui::SameLine();
            ImGui::Checkbox("wireframe", &renderer->settings.wireframe);
            // These three are remembered in settings.ini.
            const auto remembered = [this](const char* label, const char* key, bool& value) {
                if (!ImGui::Checkbox(label, &value)) return;
                settings.set(key, value ? "true" : "false");
                if (const Status saved = settings.save(userDataDirectory() + "/settings.ini"); !saved)
                    LOG_WARN("app", "setting not saved: {}", saved.error());
            };
            remembered("anti-aliasing", "graphics.anti_aliasing", renderer->settings.antiAliasing);
            remembered("clouds", "graphics.clouds", renderer->settings.clouds);
            remembered("ambient occlusion", "graphics.ambient_occlusion", renderer->settings.ambientOcclusion);
        }
    }
    ImGui::End();
}

Status Application::writeBenchmark() const {
    if (options.benchmark.empty()) return Ok{};
    const FrameSummary s = m_all.summarize();
    const gpu::DeviceCaps& caps = device->caps();
    std::string out = std::format("# gpu,{}\n# driver,{}\n# software_renderer,{}\n# size,{}x{}\n", caps.name, caps.driver,
                                  caps.software, m_size.x, m_size.y);
    out += std::format("# frames,{}\n# average_ms,{:.3f}\n# median_ms,{:.3f}\n# p99_ms,{:.3f}\n# max_ms,{:.3f}\n"
                       "# average_fps,{:.1f}\n# one_percent_low_fps,{:.1f}\n",
                       s.frames, s.averageMs, s.medianMs, s.p99Ms, s.maxMs, s.averageFps, s.onePercentLowFps);
    const f64 measured = std::max<f64>(1.0, m_measured);
    out += std::format("# breakdown_frames,{}\n", m_measured);
    for (const auto& [name, total] : m_passMs) out += std::format("# gpu_pass_ms,{},{:.3f}\n", name, total / measured);
    for (const auto& [name, total] : m_zoneMs) out += std::format("# cpu_zone_ms,{},{:.3f}\n", name, total / measured);
    out += std::format("# worker_ms,{:.3f}\n", m_workerTotalMs / measured);
    out += "frame,frame_ms,gpu_ms\n"; // gpu_ms belongs to a frame about two earlier
    for (size_t i = 0; i < m_all.samples().size(); ++i)
        out += std::format("{},{:.3f},{:.3f}\n", i + 1, m_all.samples()[i],
                           i + 1 < m_gpuTotals.size() ? m_gpuTotals[i + 1] : 0.0);
    LOG_INFO("app", "benchmark: {} frames, average {:.2f} ms, 1% low {:.1f} fps{}", s.frames, s.averageMs,
             s.onePercentLowFps, caps.software ? " [software renderer]" : "");
    return writeFileAtomic(options.benchmark, out);
}

} // namespace exo
