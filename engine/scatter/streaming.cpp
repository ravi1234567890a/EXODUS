#include "scatter/streaming.h"

#include "core/assert.h"
#include "terrain/topology.h"

#include <algorithm>
#include <cmath>

namespace exo::scatter {
namespace {

struct NearCell {
    PatchId id;
    f64 distance; // metres
};

// Cells of `level` under `id` within `reach` metres of the camera. `height` is the camera's height above the ground.
void collect(const PatchId& id, u8 level, const dvec3& direction, f64 height, f64 radius, f64 reach,
             std::vector<NearCell>& out) {
    const f64 along = terrain::PatchOutline(id).distance(direction) * radius;
    const f64 distance = std::sqrt(along * along + height * height);
    if (distance > reach) return;
    if (id.level == level) {
        out.push_back({id, distance});
        return;
    }
    for (u32 q = 0; q < 4; ++q) collect(id.child(q), level, direction, height, radius, reach, out);
}

} // namespace

size_t cellBytes(const ScatterCell& cell) { return sizeof(ScatterCell) + cell.instances.capacity() * sizeof(Instance); }

streaming::LayerDesc<ScatterCell> scatterLayer(std::shared_ptr<const Placer> placer, Range range, bool gameplay) {
    EXO_ASSERT(placer != nullptr);
    streaming::LayerDesc<ScatterCell> desc;
    static constexpr const char* kNames[kRanges] = {"near", "middle", "far"};
    desc.name = std::string(gameplay ? "objects " : "cover ") + kNames[static_cast<size_t>(range)];
    desc.role = gameplay ? streaming::LayerRole::Gameplay : streaming::LayerRole::Cosmetic;
    desc.build = [placer = std::move(placer), range, gameplay](const streaming::BuildInput& input,
                                                               const CancelToken& cancel) {
        return placer->build(PatchId::fromKey(input.id), range, gameplay, input.cosmeticDensity, cancel);
    };
    desc.byteSize = cellBytes;
    return desc;
}

ScatterStreamer::ScatterStreamer(streaming::Scheduler& scheduler, std::shared_ptr<const Placer> placer)
    : m_scheduler(scheduler), m_placer(std::move(placer)) {
    for (size_t r = 0; r < kRanges; ++r)
        for (const bool gameplay : {true, false}) {
            const Range range = static_cast<Range>(r);
            const auto& kinds = m_placer->rules().kinds;
            if (std::none_of(kinds.begin(), kinds.end(),
                             [&](const Kind& k) { return k.range == range && k.gameplay == gameplay; }))
                continue;
            m_layers.push_back({range, gameplay, scheduler.addLayer(scatterLayer(m_placer, range, gameplay)), {}});
        }
}

void ScatterStreamer::update(const dvec3& camera) {
    const f64 radius = m_placer->planet().radius;
    const f64 length = glm::length(camera);
    const dvec3 direction = camera / length;
    // Height above the reference sphere would put a camera on a mountain out of range of its own ground.
    const f64 height = std::max(0.0, length - radius - m_placer->surfaceElevation(direction));

    std::array<std::vector<NearCell>, kRanges> cells;
    for (size_t r = 0; r < kRanges; ++r) {
        const RangeRules& range = m_placer->rules().ranges[r];
        std::vector<NearCell> found;
        for (u8 face = 0; face < 6; ++face)
            collect({face, 0, 0, 0}, range.level, direction, height, radius, range.band.exit, found);
        std::unordered_set<u64> wanted;
        for (const NearCell& cell : found)
            if (range.band.wanted(m_wanted[r].contains(cell.id.key()), cell.distance)) {
                wanted.insert(cell.id.key());
                cells[r].push_back(cell);
            }
        m_wanted[r] = std::move(wanted);
    }

    for (Layer& layer : m_layers) {
        const RangeRules& range = m_placer->rules().ranges[static_cast<size_t>(layer.range)];
        layer.requests.clear();
        for (const NearCell& cell : cells[static_cast<size_t>(layer.range)]) {
            const size_t bytes =
                sizeof(ScatterCell) + m_placer->mostInstances(cell.id, layer.range, layer.gameplay) * sizeof(Instance);
            layer.requests.push_back(
                {cell.id.key(), 0, range.priority * (1.0 - cell.distance / range.band.exit), bytes, 0, false});
        }
        m_scheduler.setWanted(layer.handle, layer.requests);
    }
}

} // namespace exo::scatter
