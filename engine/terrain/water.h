#pragma once
// The ocean: its waves, the height query for ships and players, and water patches for drawing.
// docs/architecture/OCEAN.md explains the method and what a renderer has to do with it.
//
// Water patches use the land's PatchIds and a second LodSelector:
//
//   LodSelector lod(waterPlanet(planet), waterLevelErrors(planet, cells, maxLevel), settings);
//   const LodFrame& f = lod.update(view, waterResident, dt); // resident patches report {seaLevel, seaLevel}
//   WaterMesher mesher(surface, {cells});                    // builds f.requests
#include "shared/water.h"
#include "terrain/patch_mesher.h"

#include <array>
#include <memory>
#include <optional>
#include <vector>

namespace exo::terrain {

// The waves `seconds` after the start of the game. Gravity sets their speed, as in deep water.
[[nodiscard]] shader::WaterWaves waterWaves(f64 seconds, f64 gravity);
// How far the surface can move from the flat sea, metres.
[[nodiscard]] f64 waveReach();

// ------------------------------------------------------------------ the query

struct WaterPoint {
    f64 height = 0.0;  // of the surface, metres relative to the planet radius; waves included
    f64 depth = 0.0;   // of the seabed below sea level, metres
    dvec3 normal{0.0}; // of the surface, planet frame
};

// The water above or below `direction`, as drawn next to the camera and the same at every graphics setting. Empty on
// dry land and on planets without an ocean. Samples the planet once.
[[nodiscard]] std::optional<WaterPoint> waterAt(const PlanetSurface& surface, const dvec3& direction, f64 seconds);

// ------------------------------------------------------------------ patches

struct WaterVertex {
    vec3 position;         // on the flat sea, metres relative to WaterPatch::origin
    vec3 morphOffset;      // position + morphOffset is the middle of the two parent vertices ...
    vec3 parentStep;       // ... which are that middle -/+ parentStep (0 where the parent has this vertex)
    f32 depth = 0;         // metres of water above the seabed; negative on land
    f32 parentDepths[2]{}; // the depth at the two parent vertices
};
static_assert(sizeof(WaterVertex) == 48);

// Vertices are laid out as terrain's, so patchIndices(cells) draws them. The first 6 cells^2 indices are the surface.
struct WaterPatch {
    PatchId id;
    u32 version = 0;
    dvec3 origin{0};                   // planet surface frame
    std::vector<WaterVertex> vertices; // empty: all dry land, nothing to draw
    f64 spacing = 0.0;                 // metres between vertices
    f64 boundingRadius = 0.0;          // metres around origin, waves included
    f32 minDepth = 0.0f, maxDepth = 0.0f;
};

class WaterMesher {
public:
    // `surface` must outlive the mesher. 32 cells is enough: waves set the detail, not the shore.
    WaterMesher(const PlanetSurface& surface, const MeshSettings& settings);
    // Thread-safe and deterministic. Null when cancelled.
    [[nodiscard]] std::unique_ptr<WaterPatch> build(const PatchId& id, u32 version, const CancelToken& cancel) const;

private:
    const PlanetSurface& m_surface;
    MeshSettings m_settings;
};

// ------------------------------------------------------------------ level of detail

// The planet as the water's LodSelector sees it: nothing but the sea.
[[nodiscard]] PlanetDesc waterPlanet(const PlanetDesc& planet);
// Metres a level's mesh can be off: the sphere's curve between vertices, and the waves it is too coarse to show.
[[nodiscard]] std::vector<f64> waterLevelErrors(const PlanetDesc& planet, u32 cells, u32 maxLevel);
// The first level that shows every wave; a good LodSettings::maxLevel.
[[nodiscard]] u32 waterMaxLevel(const PlanetDesc& planet, u32 cells);

// ------------------------------------------------------------------ reference for the shader

struct WaterSurfacePoint {
    vec3 offset{0};
    vec3 normal{0};
};

// The single-precision originals of shaders/water_waves.glsl.
[[nodiscard]] WaterSurfacePoint waterWaveShape(const shader::WaterWaves& waves, const vec3& wrapped, const vec3& up,
                                               f32 depth, f32 spacing);
[[nodiscard]] WaterSurfacePoint waterVertexShape(const shader::WaterWaves& waves, const vec3& wrappedOrigin,
                                                 const vec3& origin, const WaterVertex& v, f32 spacing, f32 morph);
// A position modulo shader::WATER_PERIOD.
[[nodiscard]] vec3 waterWrap(const dvec3& position);

} // namespace exo::terrain
