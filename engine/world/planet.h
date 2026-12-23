#pragma once
// What the rest of the game may know about a planet. Planetary Generation implements PlanetSurface; Spaceflight,
// Ecosystems, Gameplay and Rendering use it without depending on how terrain is made.
#include "core/random.h"
#include "core/types.h"

#include <span>

namespace exo {

struct PlanetDesc {
    Seed seed;
    f64 radius = 0.0;           // metres, mean surface
    f64 maxElevation = 0.0;     // metres above radius that terrain never exceeds; bounds culling and entry checks
    f64 minElevation = 0.0;     // metres, negative below radius
    f64 seaLevel = 0.0;         // metres relative to radius
    bool hasOcean = false;
    f64 surfaceGravity = 9.81;  // m/s^2 at radius
    f64 rotationPeriod = 86400; // seconds; the axis is +Y of the planet frame
    f64 atmosphereHeight = 0.0; // metres above radius; 0 for none
};

struct SurfaceSample {
    f64 elevation = 0.0;  // metres relative to radius
    dvec3 slope{0.0};     // gradient of elevation along the reference sphere, metres per metre; tangent to it
    f32 temperature = 0;  // kelvin
    f32 moisture = 0;     // 0..1
    u8 biomes[4] = {};    // strongest first; indices into the planet's biome table
    f32 weights[4] = {1}; // add up to 1
    // Metres relative to radius: the surface of the sea, lake or river here. Under water where this is above
    // `elevation`; below it, this is dry ground. The default is far below any ground: no water.
    f64 waterElevation = -1e9;
};

// Thread-safe, allocation-free and deterministic: the same planet and arguments give the same bits everywhere.
class PlanetSurface {
public:
    virtual ~PlanetSurface() = default;
    [[nodiscard]] virtual const PlanetDesc& desc() const = 0;
    // `direction` is a unit vector in the planet surface frame. Detail with a wavelength below `minWavelength`
    // metres is left out (faded, not cut); 0 asks for full detail. Terrain patches of one level share a cutoff, so
    // their edges meet; the vertex blend joins patches of different levels.
    [[nodiscard]] virtual f64 elevation(const dvec3& direction, f64 minWavelength) const = 0;
    // Batch form for patch building. Must give exactly the same values as elevation(), which the default loops over.
    virtual void elevations(std::span<const dvec3> directions, f64 minWavelength, std::span<f64> out) const;
    [[nodiscard]] virtual SurfaceSample sample(const dvec3& direction, f64 minWavelength) const = 0;
    // Batch form of sample(), under the same rule.
    virtual void sampleBatch(std::span<const dvec3> directions, f64 minWavelength, std::span<SurfaceSample> out) const;
    // Ground and water heights alone, for water meshes: the elevation and waterElevation of sample().
    virtual void elevationsAndWater(std::span<const dvec3> directions, f64 minWavelength, std::span<f64> ground,
                                    std::span<f64> water) const;
};

// Unit terrain normal at `direction`, from a sample's elevation and slope.
[[nodiscard]] dvec3 surfaceNormal(const PlanetDesc& planet, const dvec3& direction, const SurfaceSample& s);

// Axes for "standing here": up is radial, north points at the +Y pole.
struct TangentFrame {
    dvec3 east, up, north;
};
[[nodiscard]] TangentFrame tangentFrame(const dvec3& direction);

} // namespace exo
