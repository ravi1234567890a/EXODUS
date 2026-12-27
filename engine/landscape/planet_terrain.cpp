#include "landscape/planet_terrain.h"

#include "core/assert.h"

namespace exo::landscape {

// The scheduler hands out const content that never changes. Uploading does change a tile, but only on the thread that
// owns the scheduler.
struct PlanetTerrain::Tile : NonCopyable {
    mutable TerrainPatch patch;
    mutable PatchSink* sink = nullptr; // set once uploaded
    mutable u64 handle = 0;
    ~Tile() {
        if (sink) sink->remove(handle);
    }
};

namespace {

// The scheduler's copy of the builder can outlive PlanetTerrain, so it keeps the surface alive too.
class Builder final : public TerrainPatchBuilder {
public:
    Builder(std::shared_ptr<const PlanetSurface> surface, const terrain::MeshSettings& mesh, std::vector<f64> errors)
        : m_surface(std::move(surface)), m_mesher(*m_surface, mesh, std::move(errors)) {}
    std::unique_ptr<TerrainPatch> build(const PatchId& id, u32 version, const CancelToken& cancel) const override {
        return m_mesher.build(id, version, cancel);
    }

private:
    std::shared_ptr<const PlanetSurface> m_surface;
    terrain::PatchMesher m_mesher;
};

streaming::LayerDesc<PlanetTerrain::Tile> tileLayer(std::shared_ptr<const Builder> builder, size_t bytes) {
    streaming::LayerDesc<PlanetTerrain::Tile> desc;
    desc.name = "terrain";
    desc.role = streaming::LayerRole::Terrain;
    desc.memTag = MemTag::Terrain;
    desc.build = [builder = std::move(builder)](const streaming::BuildInput& input, const CancelToken& cancel) {
        std::unique_ptr<PlanetTerrain::Tile> tile;
        if (auto patch = builder->build(PatchId::fromKey(input.id), input.version, cancel)) {
            tile = std::make_unique<PlanetTerrain::Tile>();
            tile->patch = std::move(*patch);
        }
        return tile;
    };
    desc.byteSize = [bytes](const PlanetTerrain::Tile&) { return bytes; };
    return desc;
}

size_t bytesPerPatch(const PlanetTerrainSettings& s) {
    return s.sink ? s.sink->bytesPerPatch()
                  : sizeof(TerrainPatch) + terrain::patchVertexCount(s.mesh.cells) * sizeof(TerrainVertex);
}

} // namespace

PlanetTerrain::PlanetTerrain(std::shared_ptr<const PlanetSurface> surface, streaming::Scheduler& scheduler,
                             const PlanetTerrainSettings& settings)
    : PlanetTerrain(surface, scheduler, settings,
                    terrain::estimateLevelErrors(*surface, settings.mesh, settings.lod.maxLevel)) {}

PlanetTerrain::PlanetTerrain(std::shared_ptr<const PlanetSurface> surface, streaming::Scheduler& scheduler,
                             const PlanetTerrainSettings& settings, const std::vector<f64>& levelErrors)
    : m_surface(std::move(surface)), m_scheduler(scheduler),
      m_layer(scheduler.addLayer(
          tileLayer(std::make_shared<Builder>(m_surface, settings.mesh, levelErrors), bytesPerPatch(settings)))),
      m_lod(m_surface->desc(), levelErrors, settings.lod), m_sink(settings.sink), m_cells(settings.mesh.cells),
      m_patchBytes(bytesPerPatch(settings)) {}

PlanetTerrain::~PlanetTerrain() { m_scheduler.setWanted(m_layer, std::span<const streaming::Request>()); }

void PlanetTerrain::uploadArrivals() {
    for (const streaming::Request& r : m_requests) { // most urgent first
        const auto tile = m_scheduler.find(m_layer, r.id).content;
        if (!tile || tile->sink) continue;
        const std::optional<u64> handle = m_sink->upload(tile->patch);
        if (!handle) break;
        tile->handle = *handle;
        tile->sink = m_sink;
        tile->patch.vertices = {};
    }
}

const terrain::LodFrame& PlanetTerrain::update(const terrain::LodView& view, f64 dt) {
    if (m_sink) uploadArrivals();
    const terrain::LodFrame& frame = m_lod.update(view, *this, dt);
    m_requests.clear();
    for (const terrain::PatchRequest& r : frame.requests)
        m_requests.push_back(
            {.id = r.id.key(), .priority = r.priority, .bytes = m_patchBytes, .group = r.group, .inUse = r.inUse});
    m_scheduler.setWanted(m_layer, std::span<const streaming::Request>(m_requests));
    m_frame = &frame;
    return frame;
}

std::optional<f64> PlanetTerrain::drawnElevation(const dvec3& direction) const {
    if (!m_frame) return std::nullopt;
    const FacePoint at = directionToFace(direction);
    for (const terrain::DrawnPatch& d : m_frame->drawn) {
        const f64 patches = static_cast<f64>(u64{1} << d.id.level);
        if (d.id.face != at.face || std::min(static_cast<u64>(at.s * patches), (u64{1} << d.id.level) - 1) != d.id.x ||
            std::min(static_cast<u64>(at.t * patches), (u64{1} << d.id.level) - 1) != d.id.y)
            continue;
        const f64 own = terrain::meshElevation(*m_surface, m_cells, d.id, direction);
        // A patch that has just arrived is still drawn on its parent's surface.
        const f64 blend = d.interior.lo;
        if (blend <= 0 || d.id.level == 0) return own;
        return own + (terrain::meshElevation(*m_surface, m_cells, d.id.parent(), direction) - own) * blend;
    }
    return std::nullopt;
}

std::shared_ptr<const TerrainPatch> PlanetTerrain::patch(const PatchId& id) const {
    const auto tile = m_scheduler.find(m_layer, id.key()).content;
    if (!tile || (m_sink && !tile->sink)) return nullptr;
    return {tile, &tile->patch};
}

u64 PlanetTerrain::uploaded(const PatchId& id) const {
    const auto tile = m_scheduler.find(m_layer, id.key()).content;
    EXO_ASSERT(tile && tile->sink, "patch {:x} is not uploaded", id.key());
    return tile->handle;
}

std::optional<terrain::ResidentPatches::Elevations> PlanetTerrain::find(const PatchId& id) const {
    const std::shared_ptr<const TerrainPatch> p = patch(id);
    if (!p) return std::nullopt;
    return Elevations{p->minElevation, p->maxElevation};
}

} // namespace exo::landscape
