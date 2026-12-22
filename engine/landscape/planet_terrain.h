#pragma once
// A planet's terrain, from its surface function to the patches to draw. Joins the three team modules: patches of a
// PlanetSurface are meshed on workers (terrain), as the level-of-detail selection asks for them (terrain), when the
// scheduler has time and memory for them (streaming).
//
//   PlanetTerrain terrain(surface, scheduler, {});
//   every frame:
//     const terrain::LodFrame& f = terrain.update(view, dt);
//     scheduler.update();
//     for (const terrain::DrawnPatch& d : f.drawn) draw(*terrain.patch(d.id), d);
#include "streaming/scheduler.h"
#include "terrain/lod.h"
#include "terrain/patch_mesher.h"

namespace exo::landscape {

struct PlanetTerrainSettings {
    terrain::MeshSettings mesh;
    terrain::LodSettings lod;
};

class PlanetTerrain final : public terrain::ResidentPatches, NonCopyable {
public:
    // Measures the error of every level first, which samples the surface some hundred thousand times.
    // `scheduler` must outlive this object; the layer stays in it.
    PlanetTerrain(std::shared_ptr<const PlanetSurface> surface, streaming::Scheduler& scheduler,
                  const PlanetTerrainSettings& settings);

    // Chooses patches and tells the scheduler. The result is valid until the next call. It is empty until the six
    // coarsest patches have been built.
    const terrain::LodFrame& update(const terrain::LodView& view, f64 dt);

    // Never null for a patch of the last LodFrame::drawn.
    [[nodiscard]] std::shared_ptr<const TerrainPatch> patch(const PatchId& id) const;
    [[nodiscard]] std::optional<Elevations> find(const PatchId& id) const override;

    [[nodiscard]] const PlanetSurface& surface() const { return *m_surface; }
    [[nodiscard]] const terrain::LodSelector& lod() const { return m_lod; }
    [[nodiscard]] u32 cells() const { return m_cells; }
    [[nodiscard]] streaming::LayerStats stats() const { return m_scheduler.layerStats(m_layer); }

private:
    PlanetTerrain(std::shared_ptr<const PlanetSurface> surface, streaming::Scheduler& scheduler,
                  const PlanetTerrainSettings& settings, const std::vector<f64>& levelErrors);

    std::shared_ptr<const PlanetSurface> m_surface;
    streaming::Scheduler& m_scheduler;
    streaming::Layer<TerrainPatch> m_layer;
    terrain::LodSelector m_lod;
    u32 m_cells;
    size_t m_patchBytes;
    std::vector<streaming::Request> m_requests;
};

} // namespace exo::landscape
