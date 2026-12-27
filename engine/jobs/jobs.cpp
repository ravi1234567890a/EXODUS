#include "jobs/jobs.h"

#include "core/assert.h"
#include "core/profiler.h"

#include <algorithm>
#include <memory>

namespace exo {

JobSystem::JobSystem(u32 workerCount) {
    if (workerCount == 0) workerCount = std::max(2u, std::thread::hardware_concurrency()) - 1;
    // Keep a quarter of the workers free of streaming jobs so frame work always starts promptly.
    m_streamingLimit = std::max(1u, workerCount - std::max(1u, workerCount / 4));
    m_workers.reserve(workerCount);
    for (u32 i = 0; i < workerCount; ++i) m_workers.emplace_back([this] { workerMain(); });
    LOG_INFO("jobs", "{} workers, at most {} streaming", workerCount, m_streamingLimit);
}

JobSystem::~JobSystem() {
    {
        std::scoped_lock lock(m_mutex);
        m_quit = true;
    }
    m_wake.notify_all();
    for (auto& t : m_workers) t.join();
}

void JobSystem::submit(JobPriority priority, std::function<void()> work) { push(priority, {std::move(work), nullptr}); }

void JobSystem::submit(JobPriority priority, JobCounter& counter, std::function<void()> work) {
    counter.m_pending.fetch_add(1, std::memory_order_relaxed);
    u8 lowest = counter.m_lowest.load(std::memory_order_relaxed);
    const u8 p = static_cast<u8>(priority);
    while (p > lowest && !counter.m_lowest.compare_exchange_weak(lowest, p, std::memory_order_relaxed)) {
    }
    push(priority, {std::move(work), &counter});
}

void JobSystem::push(JobPriority priority, Job job) {
    {
        std::scoped_lock lock(m_mutex);
        m_queues[static_cast<size_t>(priority)].push_back(std::move(job));
    }
    m_wake.notify_one();
    m_finished.notify_all(); // a waiter can help with it
}

bool JobSystem::popLocked(JobPriority lowestAllowed, bool isWorker, Job& out, JobPriority& priority) {
    for (size_t p = 0; p <= static_cast<size_t>(lowestAllowed); ++p) {
        priority = static_cast<JobPriority>(p);
        // The limit binds workers only: a thread waiting on streaming work must be able to run it itself.
        if (priority == JobPriority::Streaming && isWorker && !m_quit && m_streamingRunning >= m_streamingLimit)
            continue;
        if (m_queues[p].empty()) continue;
        out = std::move(m_queues[p].front());
        m_queues[p].pop_front();
        if (priority == JobPriority::Streaming) ++m_streamingRunning;
        return true;
    }
    return false;
}

bool JobSystem::runOne(JobPriority lowestAllowed, bool isWorker) {
    Job job;
    JobPriority priority{};
    {
        std::scoped_lock lock(m_mutex);
        if (!popLocked(lowestAllowed, isWorker, job, priority)) return false;
    }
    const auto start = Clock::now();
    job.work();
    job.work = nullptr; // destroy captures before anyone is told the job is done
    m_busyNanoseconds += static_cast<u64>(std::chrono::nanoseconds(Clock::now() - start).count());

    bool wakeWaiters = false;
    {
        // Under the lock so a waiter cannot check the counter and then miss the notification.
        std::scoped_lock lock(m_mutex);
        if (priority == JobPriority::Streaming) --m_streamingRunning;
        // After this the counter may be destroyed by its owner; do not touch it again.
        if (job.counter) wakeWaiters = job.counter->m_pending.fetch_sub(1, std::memory_order_acq_rel) == 1;
    }
    if (wakeWaiters) m_finished.notify_all();
    if (priority == JobPriority::Streaming) m_wake.notify_one();
    return true;
}

void JobSystem::workerMain() {
    const auto hasRunnable = [this] {
        if (!m_queues[0].empty() || !m_queues[1].empty()) return true;
        return !m_queues[2].empty() && (m_quit || m_streamingRunning < m_streamingLimit);
    };
    for (;;) {
        {
            std::unique_lock lock(m_mutex);
            m_wake.wait(lock, [&] { return m_quit || hasRunnable(); });
            if (m_quit && !hasRunnable()) return;
        }
        runOne(JobPriority::Streaming, true);
    }
}

void JobSystem::wait(JobCounter& counter) {
    for (;;) {
        // Only run jobs as urgent as those we wait for; otherwise a frame wait could pick up a slow streaming job.
        const auto lowest = static_cast<JobPriority>(counter.m_lowest.load(std::memory_order_relaxed));
        if (!counter.finished() && runOne(lowest, false)) continue;
        std::unique_lock lock(m_mutex);
        // Checked under the lock: the finishing thread is then done with the counter, and it may be destroyed.
        if (counter.finished()) return;
        m_finished.wait(lock, [&] {
            if (counter.finished()) return true;
            for (size_t p = 0; p <= static_cast<size_t>(lowest); ++p)
                if (!m_queues[p].empty()) return true;
            return false;
        });
    }
}

void JobSystem::parallelFor(u32 count, u32 grain, const std::function<void(u32, u32)>& body, JobPriority priority) {
    if (count == 0) return;
    grain = std::max(grain, 1u);
    const u32 chunks = (count - 1) / grain + 1;
    std::atomic<u32> next{0};
    const auto drain = [&] {
        for (u32 c; (c = next.fetch_add(1, std::memory_order_relaxed)) < chunks;)
            body(c * grain, c + 1 == chunks ? count : (c + 1) * grain);
    };
    JobCounter counter;
    const u32 helpers = std::min(workerCount(), chunks - 1);
    for (u32 i = 0; i < helpers; ++i) submit(priority, counter, drain);
    drain();
    wait(counter);
}

size_t JobSystem::queued(JobPriority priority) const {
    std::scoped_lock lock(m_mutex);
    return m_queues[static_cast<size_t>(priority)].size();
}

f64 JobSystem::takeBusyMilliseconds() { return static_cast<f64>(m_busyNanoseconds.exchange(0)) * 1e-6; }

} // namespace exo
