# Planet generation

`engine/noise` (`exo::noise`) is the noise library. `engine/planet` (`exo::planet`) builds planets from it.
`EarthlikeSurface` implements `exo::PlanetSurface`, which is all that other systems should use.

## Noise

- `simplex3`: 3D simplex noise with an analytic gradient, bounded by ±1. Lattice cells are hashed from the full 64-bit
  seed and 32-bit coordinates, with no permutation table. An AVX2 kernel is used when the CPU has it, and returns the
  same bits as the portable one.
- `Fractal::fbm` always has mean 0 and RMS 1, so thresholds are written in standard deviations.
- `Fractal::ridged` keeps the rounded crests of the old project's formula. `DomainWarp` moves sample positions.
- `Jet` is a value with its gradient. Build terrain from Jets and the slope comes out exact.
- Give each field its own `Seed::child("name")`.

## How the Earth-like planet is built

| Layer | Wavelength | Driven by |
|---|---|---|
| Continents, shelves, ocean basins | 1.7 radii down to about 10 km | warped fBm through a crust-like height curve |
| Mountain belts | 1.1 radii | zero lines of a slow field, so ranges are long and thin |
| Ridges | 30 km down to 60 m | ridged noise on a broad swell |
| Volcanic provinces | 0.45 radii, ridges from 11 km | threshold on slow noise |
| Hills | 9 km down to 140 m | a roughness field |
| Mesas, canyons, dunes, salt flats | 70 km down to 260 m | dry, warm land only |
| Ground bumps | 55 m down to 2 m | patches, stronger on rough land |

Planet-sized layers scale with the radius. Landforms keep real sizes in metres.

Temperature comes from latitude, altitude (6.5 K per km) and noise. Moisture has a wet equator, dry subtropics, wet
middle latitudes and dry poles, less inland. `biome.h` turns climate and terrain into smooth weights for 12 biomes.

The coastline is placed at a measured quantile, so each planet gets the ocean share its recipe asks for.

## Rules

- Only `+ - * /` and `sqrt` on doubles. Reference values in `tests/unit/noise_test.cpp` and `planet_test.cpp` pin the
  exact bits. Changing one changes every generated world, so do it on purpose and say so.
- Anything that reshapes the ground later, such as landing sites, should wrap a `PlanetSurface` in another one.

## Not done yet

- No shader version of the noise. The hash was written with 32-bit operations so that one can match it.
- No erosion, rivers, lakes, craters, caves or overhangs.
- One recipe: Earth-like.
