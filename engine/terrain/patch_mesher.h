#pragma once
// Turns a PlanetSurface into patch meshes: a grid of cells x cells quads, plus a thin skirt.
#include "world/patch.h"
#include "world/planet.h"

#include <list>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace exo::terrain {

struct MeshSettings {
    u32 cells = 64; // quads along a side; even
    // Patches whose samples PatchMesher keeps for their children, about 135 KiB each with 64 cells; 0 keeps none.
    u32 cachedParents = 512;
};

// Vertices are (cells + 1)^2 grid points, row by row in t, then 4 (cells + 1) skirt points: the edges in Edge order.
[[nodiscard]] constexpr u32 gridVertexCount(u32 cells) { return (cells + 1) * (cells + 1); }
[[nodiscard]] constexpr u32 patchVertexCount(u32 cells) { return gridVertexCount(cells) + 4 * (cells + 1); }

// The grid point (i, j) that a vertex belongs to; a skirt point belongs to the edge point above it.
[[nodiscard]] uvec2 gridPoint(u32 vertex, u32 cells);

// The parent's cells are twice as large and split along the same diagonal, from (0, 0) to (1, 1). These are the two
// parent vertices whose middle a grid point is; both are the point itself where a parent vertex exists.
struct ParentEnds {
    u32 i0, j0, i1, j1;
};
[[nodiscard]] constexpr ParentEnds parentEnds(u32 i, u32 j) {
    const u32 oi = i & 1, oj = j & 1;
    return {i - oi, j - oj, i + oi, j + oj};
}

// Triangle list shared by every patch, counter-clockwise from outside. The first 6 cells^2 indices are the surface,
// the rest the skirt. The skirt only hides single-precision rounding; edges themselves meet exactly.
[[nodiscard]] std::vector<u32> patchIndices(u32 cells);

// Average distance between neighbouring vertices, metres.
[[nodiscard]] f64 vertexSpacing(const PlanetDesc& planet, u32 cells, u32 level);
// Terrain detail that a level leaves out: what two vertices per wave cannot show.
[[nodiscard]] f64 levelWavelength(const PlanetDesc& planet, u32 cells, u32 level);

// Height, metres relative to the radius, of the mesh of patch `id` straight below or above `direction`, which must lie
// within the patch. A coarse mesh can lie far above the true ground. Samples the surface three times.
[[nodiscard]] f64 meshElevation(const PlanetSurface& surface, u32 cells, const PatchId& id, const dvec3& direction);

// Estimates, per level 0..maxLevel, how far in metres that level's mesh lies above or below the full-detail surface,
// from `samples` random places per level. `quantile` is the share of places within the result: with 1, the few steepest
// cliffs of a planet decide the detail everywhere, which costs several times the triangles.
[[nodiscard]] std::vector<f64> estimateLevelErrors(const PlanetSurface& surface, const MeshSettings& settings,
                                                   u32 maxLevel, f64 quantile = 0.99, u32 samples = 2048);

class PatchMesher final : public TerrainPatchBuilder {
public:
    // `surface` must outlive the mesher.
    PatchMesher(const PlanetSurface& surface, const MeshSettings& settings, std::vector<f64> levelErrors);
    [[nodiscard]] std::unique_ptr<TerrainPatch> build(const PatchId& id, u32 version,
                                                      const CancelToken& cancel) const override;

private:
    // What a child needs of its parent: a child's parent vertices are exactly grid points of the parent patch, so a
    // parent that was built recently does not have to be sampled again. The meshes are the same bit for bit either way.
    struct Height {
        f64 elevation = 0.0;
        dvec3 normal{0.0};
    };
    struct Cached {
        std::shared_ptr<const std::vector<Height>> grid;
        std::list<u64>::iterator age;
        u8 childrenServed = 0; // one bit each; an entry is dropped once all four have had it
    };
    [[nodiscard]] std::shared_ptr<const std::vector<Height>> takeParent(const PatchId& id) const;
    void keep(const PatchId& id, std::vector<Height> grid) const;

    mutable std::mutex m_mutex;
    mutable std::list<u64> m_ages; // most recently used first
    mutable std::unordered_map<u64, Cached> m_cache;
    const PlanetSurface& m_surface;
    MeshSettings m_settings;
    std::vector<f64> m_errors;
};

} // namespace exo::terrain
