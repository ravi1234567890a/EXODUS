#pragma once
// Start-up, the main loop and shutdown. A game derives from Application and fills in the hooks.
#include "app/debug_ui.h"
#include "core/config.h"
#include "core/profiler.h"
#include "ecs/registry.h"
#include "jobs/jobs.h"
#include "platform/window.h"
#include "render/renderer.h"
#include "world/frames.h"

#include <map>
#include <memory>
#include <string>

namespace exo {

struct LaunchOptions {
    bool headless = false;
    bool validation = false;
    bool noVsync = false;
    uvec2 size{0};          // 0: from settings
    u32 frames = 0;         // stop after this many; 0 runs until closed
    f64 fixedDelta = 0.0;   // seconds per frame; 0 uses real time. Set for reproducible captures.
    std::string screenshot; // of the last frame; needs `frames`
    std::string benchmark;  // write frame times as CSV; needs `frames`
    std::string scene;      // which scene the game shows; empty is the game itself

    static Result<LaunchOptions> parse(int argc, char** argv);
    static const char* usage();
};

class Application : NonCopyable {
public:
    explicit Application(std::string name) : m_name(std::move(name)) {}
    virtual ~Application() = default;

    int run(int argc, char** argv); // process exit code

protected:
    static constexpr f64 kFixedStep = 1.0 / 60.0; // physics and gameplay rate, independent of frame rate

    // Called once, between Device::beginFrame and endFrame, so it may upload meshes and materials.
    virtual Status onStart() { return Ok{}; }
    virtual void onFixedUpdate(f64 /*step*/) {}
    // `alpha` is how far real time is into the next fixed step, for interpolating motion.
    virtual void onUpdate(f64 /*delta*/, f64 /*alpha*/) {}
    virtual void onRender(render::RenderScene& /*scene*/) {}
    virtual void onDebugUi() {} // developer panels: only while they are shown (F1)
    virtual void onHud() {}     // the game's own display: every frame that has a window
    virtual void onStop() {} // the GPU is idle, and everything still exists

    void requestExit() { m_exit = true; }
    [[nodiscard]] uvec2 viewportSize() const { return m_size; }

    LaunchOptions options;
    Config settings; // settings.ini in the user data directory
    std::unique_ptr<JobSystem> jobs;
    std::unique_ptr<Window> window; // null when headless
    Input input;
    std::unique_ptr<gpu::Device> device;
    std::unique_ptr<render::Renderer> renderer;
    Registry registry;
    FrameTree frames;

private:
    Status start(int argc, char** argv);
    void loop();
    void stop();
    void drawOverlay();
    Status writeBenchmark() const;

    std::string m_name;
    std::unique_ptr<DebugUi> m_ui;
    render::RenderScene m_scene;
    uvec2 m_size{0};
    FrameStats m_recent{240}, m_all;
    std::vector<f64> m_gpuTotals;
    std::map<std::string, f64> m_passMs, m_zoneMs; // benchmark breakdown: sums over m_measured frames
    f64 m_workerTotalMs = 0.0;
    u32 m_measured = 0;
    f64 m_workerMs = 0;
    bool m_started = false, m_exit = false, m_showOverlay = false;
    bool m_startFailed = false;
};

} // namespace exo
