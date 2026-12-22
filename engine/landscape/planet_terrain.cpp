#include "landscape/planet_terrain.h"

#include "core/assert.h"
#include "streaming/terrain_layer.h"

#include <algorithm>

namespace exo::landscape {
namespace {

constexpr f64 kMostUrgent = 1e30; // the selector marks the coarsest patches with infinity; the scheduler wants numbers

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

} // namespace

PlanetTerrain::PlanetTerrain(std::shared_ptr<const PlanetSurface> surface, streaming::Scheduler& scheduler,
                             const PlanetTerrainSettings& settings)
    : PlanetTerrain(surface, scheduler, settings,
                    terrain::estimateLevelErrors(*surface, settings.mesh, settings.lod.maxLevel)) {}

PlanetTerrain::PlanetTerrain(std::shared_ptr<const PlanetSurface> surface, streaming::Scheduler& scheduler,
                             const PlanetTerrainSettings& settings, const std::vector<f64>& levelErrors)
    : m_surface(std::move(surface)), m_scheduler(scheduler),
      m_layer(scheduler.addLayer(
          streaming::terrainLayer(std::make_shared<Builder>(m_surface, settings.mesh, levelErrors)))),
      m_lod(m_surface->desc(), levelErrors, settings.lod), m_cells(settings.mesh.cells),
      m_patchBytes(sizeof(TerrainPatch) + terrain::patchVertexCount(m_cells) * sizeof(TerrainVertex)) {}

const terrain::LodFrame& PlanetTerrain::update(const terrain::LodView& view, f64 dt) {
    const terrain::LodFrame& frame = m_lod.update(view, *this, dt);
    m_requests.clear();
    for (const terrain::PatchRequest& r : frame.requests)
        m_requests.push_back({.id = r.id.key(),
                              .priority = std::min(r.priority, kMostUrgent),
                              .bytes = m_patchBytes,
                              .group = r.group,
                              .inUse = r.inUse});
    m_scheduler.setWanted(m_layer, std::span<const streaming::Request>(m_requests));
    return frame;
}

std::shared_ptr<const TerrainPatch> PlanetTerrain::patch(const PatchId& id) const {
    return m_scheduler.find(m_layer, id.key()).content;
}

std::optional<terrain::ResidentPatches::Elevations> PlanetTerrain::find(const PatchId& id) const {
    const std::shared_ptr<const TerrainPatch> p = patch(id);
    if (!p) return std::nullopt;
    return Elevations{p->minElevation, p->maxElevation};
}

} // namespace exo::landscape
