#pragma once
// Loads files of one type on streaming jobs and hands them to the main thread when ready.
//
//   AssetCache<TextureData> textures(jobs, loadTexture);
//   auto id = textures.request("assets/textures/rock/albedo.ktx2");   // returns at once
//   for (auto done : textures.takeCompleted()) upload(done, *textures.get(done));
#include "core/handle.h"
#include "core/result.h"
#include "jobs/jobs.h"

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace exo {

enum class AssetState : u8 { Loading, Ready, Failed };

template <typename T> class AssetCache : NonCopyable {
public:
    struct Tag;
    using Id = Handle<Tag>;
    using Loader = std::function<Result<T>(const std::string& path)>; // called on worker threads

    AssetCache(JobSystem& jobs, Loader loader) : m_jobs(jobs), m_loader(std::move(loader)) {}
    ~AssetCache() { m_jobs.wait(m_outstanding); }

    // Main thread. The same path always returns the same id until it is released.
    Id request(const std::string& path) {
        if (const auto it = m_byPath.find(path); it != m_byPath.end()) return it->second;
        const Id id = m_entries.insert({path, AssetState::Loading, nullptr});
        m_byPath.emplace(path, id);
        m_jobs.submit(JobPriority::Streaming, m_outstanding, [this, id, path] {
            Result<T> loaded = m_loader(path);
            std::scoped_lock lock(m_mutex);
            m_inbox.push_back({id, std::move(loaded)});
        });
        return id;
    }

    // Main thread, once per frame: ids that became Ready or Failed since the last call.
    std::vector<Id> takeCompleted() {
        std::vector<Arrival> arrivals;
        {
            std::scoped_lock lock(m_mutex);
            arrivals.swap(m_inbox);
        }
        std::vector<Id> done;
        for (Arrival& a : arrivals) {
            Entry* e = m_entries.get(a.id);
            if (!e) continue; // released while loading
            if (a.result) {
                e->value = std::make_unique<T>(std::move(*a.result));
                e->state = AssetState::Ready;
            } else {
                e->state = AssetState::Failed;
                LOG_ERROR("assets", "{}", a.result.error());
            }
            done.push_back(a.id);
        }
        return done;
    }

    [[nodiscard]] AssetState state(Id id) const {
        const Entry* e = m_entries.get(id);
        return e ? e->state : AssetState::Failed;
    }
    [[nodiscard]] const T* get(Id id) const {
        const Entry* e = m_entries.get(id);
        return e ? e->value.get() : nullptr;
    }
    // Frees the system-memory copy, e.g. after a GPU upload. The id stays Ready.
    void dropData(Id id) {
        if (Entry* e = m_entries.get(id)) e->value.reset();
    }
    void release(Id id) {
        if (Entry* e = m_entries.get(id)) {
            m_byPath.erase(e->path);
            m_entries.remove(id);
        }
    }
    void waitAll() { m_jobs.wait(m_outstanding); }

private:
    struct Entry {
        std::string path;
        AssetState state = AssetState::Loading;
        std::unique_ptr<T> value;
    };
    struct Arrival {
        Id id;
        Result<T> result;
    };
    JobSystem& m_jobs;
    Loader m_loader;
    JobCounter m_outstanding;
    HandlePool<Entry, Tag> m_entries;
    std::unordered_map<std::string, Id> m_byPath;
    std::mutex m_mutex;
    std::vector<Arrival> m_inbox;
};

} // namespace exo
