#pragma once
// What a planet does to a moving body: gravity, air and the heat of moving through it.
#include "core/types.h"
#include "world/planet.h"

namespace exo::physics {

// Pull towards the planet's centre, falling off with the square of the distance. `position` is from the centre.
[[nodiscard]] dvec3 gravity(const PlanetDesc& planet, const dvec3& position);

// kg/m^3 at `altitude` metres above the mean radius. Exponential, and exactly zero above atmosphereHeight.
[[nodiscard]] f64 airDensity(const PlanetDesc& planet, f64 altitude);

// Temperature in kelvin that the nose of a craft settles at when flying through air of `density` at `speed` m/s:
// Sutton-Graves convective heating balanced against radiation.
[[nodiscard]] f64 heatingTemperature(f64 density, f64 speed, f64 noseRadius, f64 ambient);

} // namespace exo::physics
