#include "core/profiler.h"

#include <algorithm>
#include <numeric>

namespace exo {

void FrameStats::add(f64 ms) {
    if (m_window == 0 || m_samples.size() < m_window) {
        m_samples.push_back(ms);
    } else {
        m_samples[m_next] = ms;
        m_next = (m_next + 1) % m_window;
    }
}

FrameSummary FrameStats::summarize() const {
    FrameSummary s;
    if (m_samples.empty()) return s;
    std::vector<f64> v = m_samples;
    std::sort(v.begin(), v.end());
    const size_t n = v.size();
    s.frames = static_cast<u32>(n);
    s.averageMs = std::accumulate(v.begin(), v.end(), 0.0) / static_cast<f64>(n);
    s.medianMs = v[n / 2];
    s.p99Ms = v[std::min(n - 1, n * 99 / 100)];
    s.maxMs = v.back();
    s.averageFps = 1000.0 / s.averageMs;
    const size_t worst = std::max<size_t>(1, n / 100);
    const f64 worstMean = std::accumulate(v.end() - static_cast<std::ptrdiff_t>(worst), v.end(), 0.0) /
                          static_cast<f64>(worst);
    s.onePercentLowFps = 1000.0 / worstMean;
    return s;
}

namespace profiler {
namespace {
thread_local std::vector<CpuZone> t_current, t_last;
thread_local Clock::time_point t_frameStart = Clock::now();
thread_local u32 t_depth = 0;
} // namespace

void beginFrame() {
    t_last.swap(t_current);
    t_current.clear();
    t_frameStart = Clock::now();
}
const std::vector<CpuZone>& lastFrame() { return t_last; }

Scope::Scope(const char* name) : m_index(t_current.size()) {
    t_current.push_back({name, millisecondsSince(t_frameStart), 0.0, t_depth++});
}
Scope::~Scope() {
    --t_depth;
    if (m_index < t_current.size()) {
        CpuZone& z = t_current[m_index];
        z.durationMs = millisecondsSince(t_frameStart) - z.startMs;
    }
}

} // namespace profiler
} // namespace exo
