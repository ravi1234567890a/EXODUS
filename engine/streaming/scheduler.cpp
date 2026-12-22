#include "streaming/scheduler.h"

#include "core/assert.h"
#include "core/random.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <exception>
#include <mutex>
#include <unordered_map>
#include <utility>

namespace exo::streaming {
namespace {

struct Key {
    u32 layer = 0;
    u64 id = 0;
    friend auto operator<=>(const Key&, const Key&) = default;
};
struct KeyHash {
    size_t operator()(const Key& key) const { return static_cast<size_t>(mix64(key.id ^ mix64(key.layer))); }
};

// Everything besides the id that a result was made from.
struct Stamp {
    u32 version = 0;
    f32 density = 1.0f;
    friend bool operator==(const Stamp&, const Stamp&) = default;
};

struct Entry {
    // From the latest requests.
    bool wanted = false;
    bool admitted = false; // wanted, and there is memory for it
    Stamp desired;
    f64 priority = 0.0;
    size_t estimate = 0;
    u64 lastNeeded = 0; // update index

    std::shared_ptr<const void> content;
    Stamp stamp; // of content
    size_t bytes = 0;

    u64 job = 0; // 0: none
    u32 failures = 0;

    [[nodiscard]] bool upToDate() const { return content && stamp == desired; }
};

struct RunningJob {
    Key key;
    Stamp stamp;
    size_t reserved = 0;
    CancelToken cancel;
    bool cancelled = false;
};

} // namespace

struct Scheduler::Impl {
    struct Completion {
        u64 job = 0;
        Built built;
        std::string error;
    };
    // Shared by the workers and the owner thread.
    struct CompletionQueue {
        std::mutex mutex;
        std::vector<Completion> items;
    };
    struct LayerState {
        ErasedLayer desc;
        std::vector<Request> requests; // sorted by id
        LayerStats stats;
        u32 running = 0;
    };

    Executor& executor;
    SchedulerConfig config;
    std::vector<LayerState> layers;
    std::unordered_map<Key, Entry, KeyHash> entries; // pointers to entries survive rehashing
    std::unordered_map<u64, RunningJob> jobs;
    CompletionQueue completions;
    std::deque<Completion> finished; // drained, not yet accepted
    std::vector<Key> wanted;
    SchedulerStats stats;
    f32 cosmeticDensity = 1.0f;
    u64 updateIndex = 0;
    u64 nextJob = 1;
    bool requestsChanged = false;

    Impl(Executor& e, const SchedulerConfig& c) : executor(e), config(c) {
        if (config.maxJobs == 0) config.maxJobs = executor.workerCount() + 2;
    }

    [[nodiscard]] bool fits(size_t bytes) const {
        const size_t used = stats.residentBytes + stats.reservedBytes;
        return used <= config.memoryBudget && bytes <= config.memoryBudget - used;
    }

    void release(const Key& key, Entry& entry) {
        if (!entry.content) return;
        LayerState& layer = layers[key.layer];
        stats.residentBytes -= entry.bytes;
        layer.stats.residentBytes -= entry.bytes;
        --layer.stats.resident;
        memory::add(layer.desc.memTag, -static_cast<i64>(entry.bytes));
        entry.content.reset();
        entry.bytes = 0;
    }

    void cancelJob(Entry& entry) {
        if (entry.job == 0) return;
        RunningJob& job = jobs.at(entry.job);
        job.cancelled = true;
        job.cancel.cancel();
        entry.job = 0;
        ++stats.cancelled;
    }

    // --- Requests ---

    void applyRequests() {
        requestsChanged = false;
        for (const Key& key : wanted) {
            Entry& entry = entries.at(key);
            if (entry.admitted) entry.lastNeeded = updateIndex;
            entry.wanted = entry.admitted = false;
        }
        wanted.clear();

        // Requests that are only useful together form one unit.
        struct Unit {
            bool required = false;
            f64 priority = 0.0;
            size_t bytes = 0;
            std::vector<Key> members; // sorted
        };
        std::vector<Unit> units;
        for (u32 l = 0; l < layers.size(); ++l) {
            LayerState& layer = layers[l];
            layer.stats.refused = 0;
            const bool gameplay = layer.desc.role == LayerRole::Gameplay;
            std::unordered_map<u64, size_t> unitOfGroup;
            for (const Request& request : layer.requests) {
                const Key key{l, request.id};
                Entry& entry = entries[key];
                const Stamp desired{request.version, layer.desc.role == LayerRole::Cosmetic ? cosmeticDensity : 1.0f};
                if (!(entry.desired == desired)) {
                    entry.desired = desired;
                    entry.failures = 0;
                }
                if (entry.job != 0 && !(jobs.at(entry.job).stamp == desired)) cancelJob(entry);
                entry.wanted = true;
                entry.estimate = request.bytes;
                wanted.push_back(key);

                size_t index = units.size();
                if (request.group != 0) index = unitOfGroup.try_emplace(request.group, index).first->second;
                const f64 priority = request.priority + layer.desc.priorityBias;
                if (index == units.size()) units.push_back({false, priority, 0, {}});
                Unit& unit = units[index];
                unit.required |= gameplay || request.inUse;
                unit.priority = std::max(unit.priority, priority);
                unit.bytes += request.bytes;
                unit.members.push_back(key);
            }
        }

        // What gets memory depends on the requests alone, never on what happens to be loaded.
        std::sort(units.begin(), units.end(), [](const Unit& a, const Unit& b) {
            if (a.required != b.required) return a.required;
            if (a.priority != b.priority) return a.priority > b.priority;
            return a.members.front() < b.members.front();
        });
        size_t used = 0;
        bool full = false;
        for (const Unit& unit : units) {
            // Once something is refused, nothing less important is admitted.
            if (!unit.required && (used > config.memoryBudget || unit.bytes > config.memoryBudget - used)) full = true;
            const bool admitted = unit.required || !full;
            if (admitted) used += unit.bytes;
            for (const Key& key : unit.members) {
                Entry& entry = entries.at(key);
                entry.admitted = admitted;
                entry.priority = unit.priority;
                if (!admitted) ++layers[key.layer].stats.refused;
            }
        }
    }

    // --- Finished work ---

    void acceptFinished() {
        {
            std::scoped_lock lock(completions.mutex);
            std::move(completions.items.begin(), completions.items.end(), std::back_inserter(finished));
            completions.items.clear();
        }
        size_t accepted = 0;
        while (!finished.empty()) {
            const Completion& next = finished.front();
            const size_t bytes = next.built.bytes;
            if (accepted > 0 && !jobs.at(next.job).cancelled && accepted + bytes > config.maxAcceptedBytesPerUpdate)
                break;
            Completion completion = std::move(finished.front());
            finished.pop_front();
            if (accept(std::move(completion))) accepted += bytes;
        }
    }

    bool accept(Completion completion) {
        const RunningJob job = std::move(jobs.extract(completion.job).mapped());
        LayerState& layer = layers[job.key.layer];
        stats.reservedBytes -= job.reserved;
        --layer.running;
        if (job.cancelled) {
            if (completion.built.content) ++stats.staleRejected;
            return false;
        }
        Entry& entry = entries.at(job.key);
        entry.job = 0;
        if (!completion.built.content) {
            ++entry.failures;
            ++stats.failures;
            LOG_WARN("streaming", "{} {:#x} version {}: attempt {} failed: {}", layer.desc.name, job.key.id,
                     job.stamp.version, entry.failures, completion.error);
            return false;
        }
        const size_t bytes = completion.built.bytes;
        if (bytes > job.reserved) ++stats.estimateOverruns;
        release(job.key, entry); // the previous version, kept until now
        entry.content = std::move(completion.built.content);
        entry.stamp = job.stamp;
        entry.bytes = bytes;
        entry.failures = 0;
        stats.residentBytes += bytes;
        layer.stats.residentBytes += bytes;
        ++layer.stats.resident;
        memory::add(layer.desc.memTag, static_cast<i64>(bytes));
        ++stats.accepted;
        return true;
    }

    // --- Release ---

    void cancelUnwanted() {
        for (auto& [id, job] : jobs) {
            if (job.cancelled) continue;
            Entry& entry = entries.at(job.key);
            if (!entry.admitted && updateIndex - entry.lastNeeded > config.cancelAfterUpdates) cancelJob(entry);
        }
    }

    void dropExpired() {
        for (auto it = entries.begin(); it != entries.end();) {
            Entry& entry = it->second;
            if (!entry.wanted && updateIndex - entry.lastNeeded > config.cacheUpdates) release(it->first, entry);
            const bool unused = !entry.wanted && entry.job == 0 && !entry.content;
            it = unused ? entries.erase(it) : std::next(it);
        }
    }

    // Content that may go when memory is short; the first to go is last.
    [[nodiscard]] std::vector<Key> evictionOrder() const {
        std::vector<std::pair<Key, const Entry*>> found;
        for (const auto& [key, entry] : entries)
            if (entry.content && !entry.admitted) found.emplace_back(key, &entry);
        std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
            const Entry &x = *a.second, &y = *b.second;
            if (x.wanted != y.wanted) return x.wanted;
            if (x.lastNeeded != y.lastNeeded) return x.lastNeeded > y.lastNeeded;
            if (x.priority != y.priority) return x.priority > y.priority;
            return a.first < b.first;
        });
        std::vector<Key> order;
        order.reserve(found.size());
        for (const auto& [key, entry] : found) order.push_back(key);
        return order;
    }

    // Sorting the cache is only worth it when memory is short, and then once per update.
    struct Evictor {
        Impl& impl;
        std::vector<Key> order;
        bool sorted = false;

        bool makeRoom(size_t bytes) {
            while (!impl.fits(bytes)) {
                if (!std::exchange(sorted, true)) order = impl.evictionOrder();
                if (order.empty()) return false;
                impl.release(order.back(), impl.entries.at(order.back()));
                order.pop_back();
                ++impl.stats.evicted;
            }
            return true;
        }
    };

    // --- New work ---

    void startJobs(Evictor& evictor) {
        struct Candidate {
            f64 priority;
            Key key;
            // Heap order: true if `a` is less important.
            static bool less(const Candidate& a, const Candidate& b) {
                return a.priority != b.priority ? a.priority < b.priority : a.key > b.key;
            }
        };
        std::vector<Candidate> queue;
        for (LayerState& layer : layers) layer.stats.failed = 0;
        for (const Key& key : wanted) {
            const Entry& entry = entries.at(key);
            if (!entry.admitted || entry.job != 0 || entry.upToDate()) continue;
            if (entry.failures >= config.maxAttempts) {
                ++layers[key.layer].stats.failed;
                continue;
            }
            queue.push_back({entry.priority + (entry.content ? 0.0 : layers[key.layer].desc.missingBoost), key});
        }
        stats.waiting = static_cast<u32>(queue.size());
        std::make_heap(queue.begin(), queue.end(), Candidate::less);

        while (!queue.empty() && jobs.size() < config.maxJobs) {
            std::pop_heap(queue.begin(), queue.end(), Candidate::less);
            const Key key = queue.back().key;
            queue.pop_back();
            if (layers[key.layer].running >= layers[key.layer].desc.maxJobs) continue;
            Entry& entry = entries.at(key);
            if (!evictor.makeRoom(entry.estimate)) {
                // The outdated content being replaced can hold the very memory that its replacement needs. One job at
                // a time may then exceed the budget.
                if (!jobs.empty()) break;
                ++stats.budgetOvercommits;
            }
            start(key, entry);
        }
        stats.running = static_cast<u32>(jobs.size());
    }

    void start(const Key& key, Entry& entry) {
        LayerState& layer = layers[key.layer];
        const u64 id = nextJob++;
        const CancelToken cancel;
        jobs.emplace(id, RunningJob{key, entry.desired, entry.estimate, cancel});
        entry.job = id;
        ++layer.running;
        stats.reservedBytes += entry.estimate;
        ++stats.started;
        --stats.waiting;
        const BuildInput input{key.id, entry.desired.version, entry.desired.density};
        // The destructor waits for every job, so jobs may refer to the queue. The build function is copied because
        // adding a layer moves the others.
        executor.submit([this, id, input, cancel, build = layer.desc.build] {
            Completion completion{id, {}, "build returned nothing"};
            if (!cancel.cancelled()) {
                try {
                    completion.built = build(input, cancel);
                } catch (const std::exception& e) {
                    completion.error = e.what();
                } catch (...) {
                    completion.error = "unknown exception";
                }
            }
            std::scoped_lock lock(completions.mutex);
            completions.items.push_back(std::move(completion));
        });
    }
};

Scheduler::Scheduler(Executor& executor, const SchedulerConfig& config)
    : m_impl(std::make_unique<Impl>(executor, config)) {}

Scheduler::~Scheduler() {
    for (auto& [id, job] : m_impl->jobs) job.cancel.cancel();
    m_impl->executor.wait();
    for (auto& [key, entry] : m_impl->entries) m_impl->release(key, entry);
}

u32 Scheduler::addErased(ErasedLayer layer) {
    EXO_ASSERT(layer.build, "streaming layer '{}' needs build and byteSize", layer.name);
    m_impl->layers.push_back({std::move(layer), {}, {}, 0});
    return static_cast<u32>(m_impl->layers.size() - 1);
}

void Scheduler::setWantedErased(u32 layer, std::span<const Request> requests) {
    EXO_ASSERT(layer < m_impl->layers.size());
    std::vector<Request>& stored = m_impl->layers[layer].requests;
    stored.assign(requests.begin(), requests.end());
    std::sort(stored.begin(), stored.end(), [](const Request& a, const Request& b) { return a.id < b.id; });
    for (size_t i = 0; i < stored.size(); ++i) {
        EXO_ASSERT(std::isfinite(stored[i].priority), "request {:#x}", stored[i].id);
        EXO_ASSERT(i == 0 || stored[i - 1].id != stored[i].id, "{:#x} requested twice", stored[i].id);
    }
    m_impl->requestsChanged = true;
}

Resident<void> Scheduler::findErased(u32 layer, u64 id) const {
    const auto it = m_impl->entries.find(Key{layer, id});
    if (it == m_impl->entries.end() || !it->second.content) return {};
    return {it->second.content, it->second.stamp.version, it->second.upToDate()};
}

void Scheduler::setCosmeticDensity(f32 density) {
    EXO_ASSERT(std::isfinite(density) && density >= 0.0f);
    if (density == m_impl->cosmeticDensity) return;
    m_impl->cosmeticDensity = density;
    m_impl->requestsChanged = true;
}

void Scheduler::update() {
    Impl& impl = *m_impl;
    ++impl.updateIndex;
    // Requests first: a result that has just become outdated must not be accepted.
    if (impl.requestsChanged) impl.applyRequests();
    impl.acceptFinished();
    impl.cancelUnwanted();
    if (impl.updateIndex % 16 == 0) impl.dropExpired(); // walks every entry
    Impl::Evictor evictor{impl, {}};
    evictor.makeRoom(0);
    impl.startJobs(evictor);
}

LayerStats Scheduler::layerStatsErased(u32 layer) const {
    EXO_ASSERT(layer < m_impl->layers.size());
    return m_impl->layers[layer].stats;
}

const SchedulerStats& Scheduler::stats() const { return m_impl->stats; }

bool Scheduler::idle() const { return m_impl->jobs.empty() && m_impl->stats.waiting == 0 && !m_impl->requestsChanged; }

} // namespace exo::streaming
