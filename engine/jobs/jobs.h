#pragma once
// Job system: a fixed pool of workers, three priorities, and counters to wait on.
//
//   JobCounter done;
//   jobs.submit(JobPriority::Streaming, done, [&] { buildChunk(id); });
//   jobs.wait(done);                      // the waiting thread runs jobs meanwhile
//   jobs.parallelFor(n, 64, [&](u32 begin, u32 end) { ... });
//
// Jobs should take 50 microseconds or more; the queue is shared and locked. Jobs must not block on I/O for
// long: use JobPriority::Streaming for file work, which never occupies every worker.
#include "core/types.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace exo {

enum class JobPriority : u8 {
    Frame,     // needed by the current frame
    Normal,    // needed soon
    Streaming, // terrain, assets, saving: may take many frames
    Count
};

class JobCounter : NonCopyable {
public:
    [[nodiscard]] bool finished() const { return m_pending.load(std::memory_order_acquire) == 0; }

private:
    friend class JobSystem;
    std::atomic<u32> m_pending{0};
    std::atomic<u8> m_lowest{0}; // lowest priority submitted, so wait() knows what it may have to run
};

class JobSystem : NonCopyable {
public:
    explicit JobSystem(u32 workerCount = 0); // 0: logical cores minus one, leaving the main thread a core
    ~JobSystem();                            // runs every queued job first

    void submit(JobPriority priority, std::function<void()> work);
    void submit(JobPriority priority, JobCounter& counter, std::function<void()> work);
    void wait(JobCounter& counter);
    void parallelFor(u32 count, u32 grain, const std::function<void(u32 begin, u32 end)>& body,
                     JobPriority priority = JobPriority::Frame);

    [[nodiscard]] u32 workerCount() const { return static_cast<u32>(m_workers.size()); }
    [[nodiscard]] size_t queued(JobPriority priority) const;
    [[nodiscard]] f64 takeBusyMilliseconds(); // total worker time since the last call

private:
    struct Job {
        std::function<void()> work;
        JobCounter* counter = nullptr;
    };
    void push(JobPriority priority, Job job);
    bool runOne(JobPriority lowestAllowed, bool isWorker);
    bool popLocked(JobPriority lowestAllowed, bool isWorker, Job& out, JobPriority& priority);
    void workerMain();

    std::vector<std::thread> m_workers;
    mutable std::mutex m_mutex;
    std::condition_variable m_wake;     // workers: a job arrived, or a streaming slot opened
    std::condition_variable m_finished; // waiters: a counter reached zero, or a job arrived
    std::array<std::deque<Job>, static_cast<size_t>(JobPriority::Count)> m_queues;
    u32 m_streamingRunning = 0;
    u32 m_streamingLimit = 1;
    bool m_quit = false;
    std::atomic<u64> m_busyNanoseconds{0};
};

} // namespace exo
