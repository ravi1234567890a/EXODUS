#pragma once
// Chooses which terrain patches to draw and which to generate. docs/architecture/TERRAIN_LOD.md explains the method.
//
//   LodSelector lod(planet, errors, {});
//   each frame:  const LodFrame& f = lod.update(view, residentPatches, dt);
//                scheduler.setWanted(f.requests);   renderer.draw(f.drawn, f.morph);
#include "terrain/topology.h"
#include "world/planet.h"

#include <span>
#include <unordered_map>
#include <vector>

namespace exo::terrain {

struct LodSettings {
    f64 pixelError = 1.5; // largest geometric error on screen, in pixels
    u32 maxLevel = 18;
    f64 morphFraction = 0.25; // share of a level's range over which it turns into its parent; below 0.5
    f64 fadeSeconds = 0.25;   // blend for patches that arrive late; 0 swaps them at once
};

struct LodView {
    dvec3 position{0.0};     // camera, planet surface frame
    f64 pixelsPerRadian = 0; // viewport height / (2 tan(vertical field of view / 2))
};

// What the selector must know about generated patches. Implemented by whoever stores them.
class ResidentPatches {
public:
    virtual ~ResidentPatches() = default;
    struct Elevations {
        f32 min, max;
    };
    // Empty when there is nothing to draw. A patch that is out of date but still drawable counts as resident, so
    // that no hole opens while its replacement is generated.
    [[nodiscard]] virtual std::optional<Elevations> find(const PatchId& id) const = 0;
};

struct PatchRequest {
    PatchId id;
    u64 group = 0;      // siblings share it; a parent is replaced only by all four, so fewer are of no use
    f64 priority = 0.0; // pixels of error on screen without this patch; larger is more urgent
    bool inUse = false; // drawn, or an ancestor of a drawn patch: must stay resident
};

// Limits on the blend towards the parent, for one part of a patch.
struct MorphClamp {
    f32 lo = 0, hi = 1;
};

struct DrawnPatch {
    PatchId id;
    bool aboveHorizon = true;         // false: hidden behind the planet's curve
    f32 morphStart = 0, morphEnd = 0; // metres of LOD distance; blend 0 at start, 1 at end
    MorphClamp interior;
    std::array<MorphClamp, 4> edges;   // by Edge, without their end points
    std::array<MorphClamp, 4> corners; // by Corner
};

// Per-frame inputs of the vertex blend, the same for every patch.
struct MorphFrame {
    f64 cameraRadius = 0.0; // metres from the planet centre
    f64 planetRadius = 0.0; // metres, elevation 0
    f64 lodRadius = 0.0;    // metres, sphere on which LOD distances are measured
    f64 clearance = 0.0;    // metres, see LodSelector
};

// Blend towards the parent, 0..1, of a vertex. `cameraDistance` is metres from the camera to the unblended vertex.
// This is the reference for the vertex shader: single precision, and the same inputs as a shader has.
[[nodiscard]] f32 morphFactor(const MorphFrame& frame, const DrawnPatch& patch, u32 i, u32 j, u32 cells,
                              f32 cameraDistance, f32 elevation);

struct LodFrame {
    std::vector<DrawnPatch> drawn;      // covers the planet exactly once
    std::vector<PatchRequest> requests; // everything that should be resident
    MorphFrame morph;
};

// LOD distance.  A patch's level depends on max(h, clearance), where h is the distance along the reference sphere
// and clearance the camera's height above the terrain around it. It never exceeds the true distance to the terrain,
// so the pixel error bound holds, and it needs no elevation data for patches that do not exist yet.
class LodSelector {
public:
    // levelErrors[level]: metres between that level's mesh and the true surface, from estimateLevelErrors.
    LodSelector(const PlanetDesc& planet, std::span<const f64> levelErrors, const LodSettings& settings);

    const LodFrame& update(const LodView& view, const ResidentPatches& resident, f64 dt);

    // Level l is used within splitRange(l) metres of LOD distance; its parent beyond.
    [[nodiscard]] f64 splitRange(u32 level) const { return m_ranges[level]; }
    [[nodiscard]] f64 levelError(u32 level) const { return m_errors[level]; }

private:
    struct Node {
        PatchId id;
        PatchOutline outline;
        bool split = false;
        f32 fade = 0;       // 1 when it has just replaced its parent, falling to 0
        f64 horizontal = 0; // metres on the LOD sphere, this frame
        ResidentPatches::Elevations elevations{0, 0};
    };
    Node* node(const PatchId& id);
    Node& add(const PatchId& id, const ResidentPatches::Elevations& elevations, f32 fade);
    void computeRanges(f64 pixelsPerRadian);
    void computeClearance(f64 cameraElevation);
    [[nodiscard]] f64 distance(const Node& n) const;
    [[nodiscard]] bool wantsSplit(const Node& n) const;
    [[nodiscard]] f64 pixelsWithout(const Node& parent, const LodView& view) const;
    void fade(f64 dt);
    void mergeFar(const ResidentPatches& resident);
    void splitNear(const ResidentPatches& resident);
    [[nodiscard]] bool canMerge(const Node& n);
    [[nodiscard]] bool canSplit(const Node& n);
    [[nodiscard]] bool aboveHorizon(const Node& n) const;
    void output(const LodView& view);
    [[nodiscard]] DrawnPatch describe(const Node& n);

    PlanetDesc m_planet;
    LodSettings m_settings;
    std::vector<f64> m_errors, m_ranges;
    std::unordered_map<u64, Node> m_nodes;                              // every drawn patch and all its ancestors
    std::array<std::vector<PatchId>, PatchId::kMaxLevel + 1> m_byLevel; // scratch: patches to merge or split
    dvec3 m_cameraDirection{0, 1, 0};
    LodFrame m_frame;
};

} // namespace exo::terrain
