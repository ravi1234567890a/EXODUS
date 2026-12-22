#pragma once
// Where generation runs. The scheduler only needs this much of the job system, so tests can choose the order in which
// jobs finish.
#include "jobs/jobs.h"

namespace exo::streaming {

class Executor {
public:
    virtual ~Executor() = default;
    // Runs `work` exactly once, on any thread, now or later.
    virtual void submit(std::function<void()> work) = 0;
    // Returns when everything submitted has run.
    virtual void wait() = 0;
    [[nodiscard]] virtual u32 workerCount() const = 0;
};

class JobSystemExecutor final : public Executor {
public:
    explicit JobSystemExecutor(JobSystem& jobs) : m_jobs(jobs) {}
    ~JobSystemExecutor() override { m_jobs.wait(m_counter); }

    void submit(std::function<void()> work) override {
        m_jobs.submit(JobPriority::Streaming, m_counter, std::move(work));
    }
    void wait() override { m_jobs.wait(m_counter); }
    [[nodiscard]] u32 workerCount() const override { return m_jobs.workerCount(); }

private:
    JobSystem& m_jobs;
    JobCounter m_counter;
};

} // namespace exo::streaming
