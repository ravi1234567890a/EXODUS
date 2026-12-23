#pragma once
// The noise fields of an Earth-like planet, and the kernel that turns them into ground. Internal to engine/planet.
#include "noise/fractal.h"

namespace exo::planet {

struct EarthlikeFields {
    f64 radius = 0.0, mountainHeight = 0.0, equatorTemperature = 0.0, poleTemperature = 0.0;
    f64 shore = 0.0;          // continent value at the coastline
    f64 continentScale = 1.0; // brings this planet's continent field to unit deviation
    noise::DomainWarp continentWarp;
    noise::Fractal continent, belt, beltGate, range, crest;
    noise::Fractal roughness, hills;
    noise::Fractal mesaProvince, mesa, canyon;
    noise::DomainWarp duneWarp;
    noise::Fractal duneLarge, duneSmall;
    noise::Fractal volcanicProvince, volcanic;
    noise::Fractal patches, bumps;
    noise::Fractal temperature, moisture;
};

inline constexpr f64 kEarthlikeMaxElevation = 8500, kEarthlikeMinElevation = -6500;

// What the kernel returns for four points.
struct Ground4 {
    f64 elevation[4], slopeX[4], slopeY[4], slopeZ[4];
    f64 temperature[4], moisture[4], mountain[4], volcanic[4], saltBasin[4];
};

// `cache` may hold anything left by earlier calls with the same fields. Both are compiled from earthlike_kernel.inl and
// return the same bits.
void evaluatePortable(const EarthlikeFields& f, const dvec3 (&directions)[4], f64 minWavelength,
                      noise::CornerCache& cache, Ground4& out);
void evaluateAvx2(const EarthlikeFields& f, const dvec3 (&directions)[4], f64 minWavelength, noise::CornerCache& cache,
                  Ground4& out);
[[nodiscard]] bool cpuHasAvx2();

} // namespace exo::planet
