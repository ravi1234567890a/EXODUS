#pragma once
// Scatter cells as streaming layers, and the choice of which cells are wanted around the camera.
#include "scatter/placement.h"
#include "streaming/scheduler.h"

#include <unordered_set>

namespace exo::scatter {

// Memory of a cell with this many objects, the upper bound that requests carry.
[[nodiscard]] size_t cellBytes(const ScatterCell& cell);

[[nodiscard]] streaming::LayerDesc<ScatterCell> scatterLayer(std::shared_ptr<const Placer> placer, Range range,
                                                             bool gameplay);

// Keeps one streaming layer per range and role that has kinds, and asks for the cells around the camera.
class ScatterStreamer {
public:
    ScatterStreamer(streaming::Scheduler& scheduler, std::shared_ptr<const Placer> placer);

    // `camera` is in the planet surface frame, metres. Call before Scheduler::update.
    void update(const dvec3& camera);

    struct Layer {
        Range range;
        bool gameplay;
        streaming::Layer<ScatterCell> handle;
        std::vector<streaming::Request> requests; // of the last update
    };
    [[nodiscard]] const std::vector<Layer>& layers() const { return m_layers; }

private:
    streaming::Scheduler& m_scheduler;
    std::shared_ptr<const Placer> m_placer;
    std::vector<Layer> m_layers;
    std::array<std::unordered_set<u64>, kRanges> m_wanted; // cells wanted last time, for hysteresis
};

} // namespace exo::scatter
