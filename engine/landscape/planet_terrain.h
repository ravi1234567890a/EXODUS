#pragma once
// A planet's terrain, from its surface function to the patches to draw. Joins the three team modules: patches of a
// PlanetSurface are meshed on workers (terrain), as the level-of-detail selection asks for them (terrain), when the
// scheduler has time and memory for them (streaming).
//
//   PlanetTerrain terrain(surface, scheduler, {});
//   every frame:
//     const terrain::LodFrame& f = terrain.update(view, dt);
//     scheduler.update();
//     for (const terrain::DrawnPatch& d : f.drawn) draw(terrain.uploaded(d.id), d);
#include "streaming/scheduler.h"
#include "terrain/lod.h"
#include "terrain/patch_mesher.h"

namespace exo::landscape {

// Where finished patches go to be drawn. Called on the thread that owns the terrain.
class PatchSink {
public:
    virtual ~PatchSink() = default;
    // Copies the patch and returns a handle to it, or nothing when there is no room now; it is then offered again.
    [[nodiscard]] virtual std::optional<u64> upload(const TerrainPatch& patch) = 0;
    virtual void remove(u64 handle) = 0;
    [[nodiscard]] virtual size_t bytesPerPatch() const = 0;
};

struct PlanetTerrainSettings {
    terrain::MeshSettings mesh;
    terrain::LodSettings lod;
    // With a sink, a patch counts as resident once uploaded, its vertices leave system memory, and the scheduler's
    // budget counts the sink's bytes. Must outlive the scheduler. Without one, patches keep their vertices.
    // The sink must have room for the scheduler's whole memory budget: patches that are no longer wanted stay uploaded
    // until the scheduler needs their memory, so a smaller sink fills up and detail stops arriving for seconds.
    PatchSink* sink = nullptr;
};

class PlanetTerrain final : public terrain::ResidentPatches, NonCopyable {
public:
    // Measures the error of every level first, which samples the surface some hundred thousand times.
    // `scheduler` must outlive this object; the layer stays in it.
    PlanetTerrain(std::shared_ptr<const PlanetSurface> surface, streaming::Scheduler& scheduler,
                  const PlanetTerrainSettings& settings);
    // Withdraws every request. The patches go when the scheduler next needs the memory, or with it.
    ~PlanetTerrain() override;

    // Uploads what has arrived, chooses patches and tells the scheduler. The result is valid until the next call. It is
    // empty until the six coarsest patches have been built.
    const terrain::LodFrame& update(const terrain::LodView& view, f64 dt);

    // Never null for a patch of the last LodFrame::drawn. Without vertices if there is a sink.
    [[nodiscard]] std::shared_ptr<const TerrainPatch> patch(const PatchId& id) const;
    // The sink's handle, for a patch of the last LodFrame::drawn.
    [[nodiscard]] u64 uploaded(const PatchId& id) const;
    [[nodiscard]] std::optional<Elevations> find(const PatchId& id) const override;

    // Height of the drawn ground at `direction`, metres relative to the radius, as of the last update; far above or
    // below the true ground while detail is still on its way. Empty before anything is drawn.
    [[nodiscard]] std::optional<f64> drawnElevation(const dvec3& direction) const;

    [[nodiscard]] const PlanetSurface& surface() const { return *m_surface; }
    [[nodiscard]] const terrain::LodSelector& lod() const { return m_lod; }
    [[nodiscard]] u32 cells() const { return m_cells; }
    [[nodiscard]] streaming::LayerStats stats() const { return m_scheduler.layerStats(m_layer); }

    struct Tile; // a patch and its handle

private:
    void uploadArrivals();
    PlanetTerrain(std::shared_ptr<const PlanetSurface> surface, streaming::Scheduler& scheduler,
                  const PlanetTerrainSettings& settings, const std::vector<f64>& levelErrors);

    std::shared_ptr<const PlanetSurface> m_surface;
    streaming::Scheduler& m_scheduler;
    streaming::Layer<Tile> m_layer;
    terrain::LodSelector m_lod;
    PatchSink* m_sink;
    u32 m_cells;
    size_t m_patchBytes;
    std::vector<streaming::Request> m_requests;
    const terrain::LodFrame* m_frame = nullptr; // of the last update; owned by m_lod
};

} // namespace exo::landscape
