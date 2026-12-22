#pragma once
// Frame-time statistics and scoped CPU zones. GPU zones come from gpu::Device::gpuTimings().
#include "core/types.h"

#include <chrono>
#include <string>
#include <vector>

namespace exo {

using Clock = std::chrono::steady_clock;
inline f64 millisecondsSince(Clock::time_point t) {
    return std::chrono::duration<f64, std::milli>(Clock::now() - t).count();
}

struct FrameSummary {
    u32 frames = 0;
    f64 averageMs = 0, medianMs = 0, p99Ms = 0, maxMs = 0;
    f64 averageFps = 0;
    f64 onePercentLowFps = 0; // mean rate over the slowest 1% of frames
};

class FrameStats {
public:
    explicit FrameStats(size_t window = 0) : m_window(window) {} // 0 keeps every frame (benchmarks)
    void add(f64 milliseconds);
    [[nodiscard]] FrameSummary summarize() const;
    [[nodiscard]] const std::vector<f64>& samples() const { return m_samples; }

private:
    size_t m_window, m_next = 0;
    std::vector<f64> m_samples;
};

struct CpuZone {
    const char* name; // string literal
    f64 startMs, durationMs;
    u32 depth;
};

namespace profiler {
void beginFrame();                                    // main thread, once per frame
[[nodiscard]] const std::vector<CpuZone>& lastFrame(); // main-thread zones of the previous frame

class Scope : NonCopyable {
public:
    explicit Scope(const char* name);
    ~Scope();

private:
    size_t m_index;
};
} // namespace profiler

} // namespace exo

#define EXO_CONCAT2(a, b) a##b
#define EXO_CONCAT(a, b) EXO_CONCAT2(a, b)
// Main thread only; the job system records worker time separately.
#define PROFILE_ZONE(name) ::exo::profiler::Scope EXO_CONCAT(profileScope, __LINE__)(name)
