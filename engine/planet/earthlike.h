#pragma once
// An Earth-like planet: continents, mountain belts, canyons, mesas, dunes, volcanic provinces and a climate.
//
// Everything is evaluated in 3D on the reference sphere, so there are no seams or poles. Planet-sized structure scales
// with the radius; mountains and anything smaller keep real sizes in metres, because gravity and erosion set those.
//
// The result depends only on (recipe, direction, minWavelength). Later systems that reshape the ground, such as landing
// sites, can wrap a PlanetSurface in another one: they query this one for height, slope and biome, then blend over it.
#include "planet/biome.h"
#include "planet/earthlike_fields.h"
#include "planet/water.h"
#include "world/planet.h"

#include <span>

namespace exo::planet {

// Raised whenever the same recipe gives a different world, so that saves can tell. Version 3 moved the landing area to
// a place with a view, and the story sites with it (planet/sites.h). Version 4 gave the mountains gullies and cliffs,
// which moved them again.
inline constexpr u32 kEarthlikeGeneratorVersion = 4;

struct EarthlikeRecipe {
    Seed seed;
    f64 radius = 1.5e6;           // metres
    f64 oceanFraction = 0.6;      // of the surface, met to within about 3 %
    f64 mountainHeight = 5200;    // metres, scale of the ranges; the highest peaks reach about this
    f64 equatorTemperature = 302; // kelvin, at sea level
    f64 poleTemperature = 248;    // kelvin, at sea level
};

class EarthlikeSurface final : public PlanetSurface {
public:
    // Places the coastline and works out where water drains, which takes a few tenths of a second.
    explicit EarthlikeSurface(const EarthlikeRecipe& recipe);

    [[nodiscard]] const PlanetDesc& desc() const override { return m_desc; }
    [[nodiscard]] f64 elevation(const dvec3& direction, f64 minWavelength) const override;
    [[nodiscard]] SurfaceSample sample(const dvec3& direction, f64 minWavelength) const override;
    // All biomes rather than the strongest four, for maps and tests.
    [[nodiscard]] BiomeWeights biomes(const dvec3& direction, f64 minWavelength) const;

    // Cheaper than sampleBatch when biomes and slope are not needed.
    void elevations(std::span<const dvec3> directions, f64 minWavelength, std::span<f64> out) const override;
    // Same results as sample(), several times faster per point.
    void sampleBatch(std::span<const dvec3> directions, f64 minWavelength, std::span<SurfaceSample> out) const override;

    void elevationsAndWater(std::span<const dvec3> directions, f64 minWavelength, std::span<f64> ground,
                            std::span<f64> water) const override;

    enum class Kernel { Best, Portable, Avx2 };
    void selectKernel(Kernel kernel); // for tests; Best is the default
    [[nodiscard]] const WaterNetwork& water() const { return m_water; }

private:
    using Evaluate = void (*)(const EarthlikeFields&, const dvec3 (&)[4], f64, noise::CornerCache&, Ground4&);
    void addWater(const dvec3 (&directions)[4], int count, f64 minWavelength, Ground4& g) const;
    void buildWater(Seed seed);
    [[nodiscard]] Ground4 evaluateOne(const dvec3& direction, f64 minWavelength) const;
    template <typename Store>
    void evaluateAll(std::span<const dvec3> directions, f64 minWavelength, const Store& store) const;
    [[nodiscard]] static BiomeWeights classifyLane(const Ground4& g, int lane, f64 minWavelength);
    [[nodiscard]] static SurfaceSample toSample(const Ground4& g, int lane, f64 minWavelength);

    PlanetDesc m_desc;
    EarthlikeFields m_fields;
    WaterNetwork m_water;
    Evaluate m_evaluate = nullptr;
};

} // namespace exo::planet
