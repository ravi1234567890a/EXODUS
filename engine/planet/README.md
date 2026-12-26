# Planet generation

`engine/noise` (`exo::noise`) is the noise library. `engine/planet` (`exo::planet`) builds planets from it.
`EarthlikeSurface` implements `exo::PlanetSurface`, which is all that other systems should use.

## Noise

- `simplex3`: 3D simplex noise with an analytic gradient, bounded by ±1. Lattice cells are hashed from the full 64-bit
  seed and 32-bit coordinates, with no permutation table.
- `Fractal::fbm` always has mean 0 and RMS 1, so thresholds are written in standard deviations.
- `Fractal::ridged` keeps the rounded crests of the old project's formula. `DomainWarp` moves sample positions.
- `Jet` is a value with its gradient. Build terrain from Jets and the slope comes out exact.
- `shaders/noise.glsl` is the shader version of simplex noise and fBm. Hashes match exactly. Positions go in as a
  lattice cell and a float offset, from `toLattice` or `Fractal::octavesAt`. Ridges and warps have no shader version yet.
- Give each field its own `Seed::child("name")`.

## Speed

Terrain samples planets in batches, and noise is nearly all of the cost. `noise/lanes.inl` evaluates four points at once.
It is compiled twice, for AVX2 and portably, and the planet picks one at run time. Visual Studio builds the AVX2 file with `/arch:AVX2`: without it, each patch took
about five times as long. A Windows build therefore expects a CPU with AVX2 (2013 or later). `CornerCache` keeps the gradients of
the last noise cell per octave, because neighbouring vertices share a cell in every coarse octave. None of this may change
a result: tests compare the kernels, the batch splits and the one-point functions bit for bit.

Use `sampleBatch` with neighbouring points next to each other. `sample()` evaluates four copies of one point.

## How the Earth-like planet is built

| Layer | Wavelength | Driven by |
|---|---|---|
| Continents, shelves, ocean basins | 1.7 radii down to about 10 km | warped fBm through a crust-like height curve |
| Mountain belts | 1.1 radii | zero lines of a slow field, so ranges are long and thin |
| Ridges | 30 km down to 60 m | ridged noise on a broad swell |
| Gullies and cliffs | 2.6 km down to 50 m, beds of 340 m and 110 m | upside-down ridged noise; heights drawn into ledges |
| Volcanic provinces | 0.45 radii, ridges from 11 km | threshold on slow noise |
| Hills | 9 km down to 140 m | a roughness field |
| Mesas, canyons, dunes, salt flats | 70 km down to 260 m | dry, warm land only |
| Ground bumps | 55 m down to 2 m | patches, stronger on rough land |

Planet-sized layers scale with the radius. Landforms keep real sizes in metres.

Temperature comes from latitude, altitude (6.5 K per km) and noise. Moisture has a wet equator, dry subtropics, wet
middle latitudes and dry poles, less inland. `biome.h` turns climate and terrain into smooth weights for 12 biomes. For
coarse samples it averages each threshold over the heights within one vertex spacing (half of `minWavelength`), so narrow
bands such as beaches fade from afar and keep about their true share of the ground.

## Rivers and lakes

`water.h`. Where water goes depends on the whole planet, so the constructor works it out once: it takes heights and
moisture at 98,304 points about 18 km apart, floods inwards from the sea so that every point drains somewhere and every
hollow fills to its way out, and adds up the rain that passes each point. That takes about 0.15 s and gives some 11,000
stretches of valley, river and lake, which a sample looks up by cell.

Near a stretch, ground is cut down to V-shaped valley walls, pressed into a flat floodplain and then cut again for the
channel. Lakes get a bed, a shore and a rim. A noise displacement bends rivers and roughens shores.
`SurfaceSample::waterElevation` is the water surface: under water where it is above `elevation`. It holds the river or
lake level for at least 120 m beyond the water's edge and is at sea level far from any. `elevationsAndWater` returns
both heights without the cost of climate and biomes. Rivers fade out of
samples coarser than a few hundred metres, valleys from 3 km, lakes from 6 km.

The coastline is placed at a measured quantile, so each planet gets the ocean share its recipe asks for.

## Story sites

`sites.h`. `placeSites` takes what each site needs (biomes, height, slope, distance from the first site, pad size) and
returns where it goes, on dry ground. Each site's search is seeded by its id. `SiteSurface` wraps a surface and levels
the pads. Line of sight between sites is not considered.

With `view` set on the first request, the landing area is chosen for what is seen from it. 30,000 places get a short
look (flat where the pad goes, something rising to the north), and the best 48 suitable ones a full look around the
horizon. The score favours a peak or cliff 7 to 14 degrees up to the north, the way a ship parked with heading 0 faces,
that stands above the rest of the horizon, with water in front as a bonus. It costs about half a second at load. The
ground itself is not changed.

## Rules

- Only `+ - * /` and `sqrt` on doubles. Reference values in `tests/unit/noise_test.cpp` and `planet_test.cpp` pin the
  exact bits, as does
  `planet_water_test.cpp`. Changing one changes every generated world, so do it on purpose, say so and raise
  `kEarthlikeGeneratorVersion`.
- Anything that reshapes the ground later, such as landing sites, wraps a `PlanetSurface` in another one. A wrapper
  must keep `PlanetDesc::minElevation` and `maxElevation` true for the reshaped ground, because terrain culls and picks
  detail with them. It must also return the true slope of its own surface, and depend only on its inputs.

## Not done yet

- No craters, caves or overhangs. Valleys follow the drainage network only; there are no gullies between them.
- No waterfalls, deltas or water flow for gameplay. Rivers cannot be seen from orbit: they fade out with the detail.
- One recipe: Earth-like.
