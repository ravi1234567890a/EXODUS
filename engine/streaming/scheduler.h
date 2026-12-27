#pragma once
// Decides when content is generated and released. Each kind of content is a layer: terrain, and one per scenery range.
// The layer's owner says what it wants; the scheduler generates it on workers, nearest first, within one memory budget.
//
//   Scheduler scheduler(executor, config);
//   Layer<TerrainPatch> terrain = scheduler.addLayer(terrainLayer(builder));
//   every frame:
//     scheduler.setWanted(terrain, requests);
//     scheduler.update();
//     Resident<TerrainPatch> patch = scheduler.find(terrain, id.key());
//
// Everything here belongs to one thread. Only LayerDesc::build runs on workers.
#include "core/memory.h"
#include "core/types.h"
#include "streaming/executor.h"
#include "world/patch.h"

#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace exo::streaming {

enum class LayerRole : u8 {
    Gameplay, // can be scanned, collected or collided with: never refused memory, never told about graphics quality
    Terrain,  // may be refused memory; ignores graphics quality
    Cosmetic, // may be refused memory; receives the cosmetic density
};

struct BuildInput {
    u64 id = 0;
    u32 version = 0;
    f32 cosmeticDensity = 1.0f; // always 1 for Gameplay and Terrain layers
};

template <typename T> struct LayerDesc {
    std::string name;
    LayerRole role = LayerRole::Cosmetic;
    MemTag memTag = MemTag::General;
    // Runs on workers, several at once. The result must depend only on the input. Null means cancelled; null without
    // being cancelled, or an exception, is a failure.
    std::function<std::unique_ptr<T>(const BuildInput&, const CancelToken&)> build;
    std::function<size_t(const T&)> byteSize;
    f64 priorityBias = 0.0; // added to every priority, to rank layers against each other
    f64 missingBoost = 0.0; // added while there is not even an outdated result to show
    u32 maxJobs = ~0u;      // keeps one layer from taking every worker
};

struct Request {
    u64 id = 0;
    u32 version = 0;    // raise it when the inputs of build() change; other versions are out of date
    f64 priority = 0.0; // larger is more important; may be infinite
    size_t bytes = 0;   // upper bound of the result's size
    // Requests with the same non-zero group are only useful together: they start together, and are given memory
    // together or not at all.
    u64 group = 0;
    bool inUse = false; // never evicted or refused memory
};

template <typename T> struct Resident {
    std::shared_ptr<const T> content; // null if there is none
    u32 version = 0;
    bool upToDate = false; // false while a replacement is on its way: keep showing this one
    explicit operator bool() const { return content != nullptr; }
};

template <typename T> struct Layer {
    u32 index = ~0u;
};

struct SchedulerConfig {
    size_t memoryBudget = size_t{512} << 20; // bytes: resident content plus the estimates of running jobs
    // 0: two more than there are workers. Few, because work already handed over can no longer be re-prioritised.
    u32 maxJobs = 0;
    size_t maxAcceptedBytesPerUpdate = size_t{32} << 20; // spreads out uploads; one result is always accepted
    u32 cancelAfterUpdates = 3;                          // unwanted jobs get this long to be wanted again
    u32 cacheUpdates = 600;                              // unwanted content is kept this long if memory allows
    u32 maxAttempts = 3;                                 // per version
};

struct LayerStats {
    size_t residentBytes = 0;
    u32 resident = 0;
    u32 refused = 0; // wanted, but no memory for it: the owner should ask for less detail
    u32 failed = 0;  // given up on until the version changes
};

struct SchedulerStats {
    size_t residentBytes = 0;
    size_t reservedBytes = 0; // estimates of running jobs, including cancelled ones that have not returned yet
    u32 running = 0;
    u32 waiting = 0; // needed but not handed to a worker yet
    // Totals.
    u64 started = 0, accepted = 0, cancelled = 0, staleRejected = 0, failures = 0, evicted = 0;
    u64 estimateOverruns = 0;  // results larger than their estimate
    u64 budgetOvercommits = 0; // jobs started over budget because nothing else could make progress
};

class Scheduler : NonCopyable {
public:
    explicit Scheduler(Executor& executor, const SchedulerConfig& config = {});
    ~Scheduler(); // cancels running jobs and waits for them

    template <typename T> [[nodiscard]] Layer<T> addLayer(LayerDesc<T> desc) {
        ErasedLayer erased{std::move(desc.name), desc.role,         desc.memTag, {},
                           desc.priorityBias,    desc.missingBoost, desc.maxJobs};
        if (desc.build && desc.byteSize)
            erased.build = [build = std::move(desc.build), byteSize = std::move(desc.byteSize)](
                               const BuildInput& input, const CancelToken& cancel) -> Built {
                std::shared_ptr<const T> content = build(input, cancel);
                const size_t bytes = content ? byteSize(*content) : 0;
                return {std::move(content), bytes};
            };
        return {addErased(std::move(erased))};
    }

    // Replaces everything the layer wants. Ids must not repeat.
    template <typename T> void setWanted(Layer<T> layer, std::span<const Request> requests) {
        setWantedErased(layer.index, requests);
    }

    // The result stays valid for as long as the caller holds the pointer, also after eviction.
    template <typename T> [[nodiscard]] Resident<T> find(Layer<T> layer, u64 id) const {
        Resident<void> r = findErased(layer.index, id);
        return {std::static_pointer_cast<const T>(std::move(r.content)), r.version, r.upToDate};
    }

    // Changing it regenerates Cosmetic layers only.
    void setCosmeticDensity(f32 density);

    // Takes in finished work, releases what is no longer needed and starts new jobs. Call once per frame.
    void update();

    template <typename T> [[nodiscard]] LayerStats layerStats(Layer<T> layer) const {
        return layerStatsErased(layer.index);
    }
    [[nodiscard]] const SchedulerStats& stats() const;
    // Everything wanted is resident, refused or given up on, and no job is running.
    [[nodiscard]] bool idle() const;

private:
    struct Built {
        std::shared_ptr<const void> content;
        size_t bytes = 0;
    };
    struct ErasedLayer {
        std::string name;
        LayerRole role;
        MemTag memTag;
        std::function<Built(const BuildInput&, const CancelToken&)> build;
        f64 priorityBias, missingBoost;
        u32 maxJobs;
    };
    struct Impl;

    u32 addErased(ErasedLayer layer);
    void setWantedErased(u32 layer, std::span<const Request> requests);
    [[nodiscard]] Resident<void> findErased(u32 layer, u64 id) const;
    [[nodiscard]] LayerStats layerStatsErased(u32 layer) const;

    std::unique_ptr<Impl> m_impl;
};

} // namespace exo::streaming
