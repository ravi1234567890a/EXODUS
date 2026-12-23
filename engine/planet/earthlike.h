#pragma once
// An Earth-like planet: continents, mountain belts, canyons, mesas, dunes, volcanic provinces and a climate.
//
// Everything is evaluated in 3D on the reference sphere, so there are no seams or poles. Planet-sized structure scales
// with the radius; mountains and anything smaller keep real sizes in metres, because gravity and erosion set those.
//
// The result depends only on (recipe, direction, minWavelength). Later systems that reshape the ground, such as landing
// sites, can wrap a PlanetSurface in another one: they query this one for height, slope and biome, then blend over it.
#include "noise/fractal.h"
#include "planet/biome.h"
#include "world/planet.h"

namespace exo::planet {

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
    // Samples the continent field a few thousand times to place the coastline, which takes milliseconds.
    explicit EarthlikeSurface(const EarthlikeRecipe& recipe);

    [[nodiscard]] const PlanetDesc& desc() const override { return m_desc; }
    [[nodiscard]] f64 elevation(const dvec3& direction, f64 minWavelength) const override;
    [[nodiscard]] SurfaceSample sample(const dvec3& direction, f64 minWavelength) const override;
    // All biomes rather than the strongest four, for maps and tests.
    [[nodiscard]] BiomeWeights biomes(const dvec3& direction, f64 minWavelength) const;

private:
    struct Ground {
        noise::Jet elevation; // gradient not yet projected onto the sphere
        noise::Jet temperature, moisture;
        f64 mountain = 0.0, volcanic = 0.0, saltBasin = 0.0;
    };
    [[nodiscard]] noise::Jet continent(const dvec3& p, f64 minWavelength) const;
    [[nodiscard]] noise::Jet dunes(const dvec3& p, f64 minWavelength) const;
    [[nodiscard]] Ground evaluate(const dvec3& direction, f64 minWavelength) const;
    [[nodiscard]] static BiomeWeights classifyGround(const Ground& g, const dvec3& slope);

    EarthlikeRecipe m_recipe;
    PlanetDesc m_desc;
    f64 m_shore = 0.0;          // continent value at the coastline
    f64 m_continentScale = 1.0; // brings this planet's continent field to unit deviation
    noise::DomainWarp m_continentWarp;
    noise::Fractal m_continent, m_belt, m_beltGate, m_range, m_crest;
    noise::Fractal m_roughness, m_hills;
    noise::Fractal m_mesaProvince, m_mesa, m_canyon;
    noise::DomainWarp m_duneWarp;
    noise::Fractal m_duneLarge, m_duneSmall;
    noise::Fractal m_volcanicProvince, m_volcanic;
    noise::Fractal m_patches, m_bumps;
    noise::Fractal m_temperature, m_moisture;
};

} // namespace exo::planet
