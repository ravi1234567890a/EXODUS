# Ocean

`engine/terrain/water.h` holds the waves, the height query and the water patches. `shaders/water_waves.glsl` is the
shader half. Drawing and shading belong to rendering.

## Waves

- Twelve trochoidal (Gerstner) waves from 160 m to 4.5 m, 0.70 m to 0.022 m in amplitude. A fixed sea: no wind,
  weather or swell yet.
- Each is a function of the 3D planet position, so there are no patch, face or pole seams. Its phase repeats every
  4096 m along each axis, so a position can be reduced in double precision before the GPU sees it.
- A wave fades where it would run straight up out of the ground. The twelve run along six axes, so others remain.
- Speed follows deep water. Waves die out as the depth falls to 0; they do not break or bend towards the shore.

## Height query

`waterAt(surface, direction, seconds)` returns height, seabed depth and normal, or nothing on dry land. It includes
every wave, so it does not depend on graphics settings. Ships and players should use it, never the drawn mesh.

## Patches and level of detail

Water has its own `LodSelector` over `waterPlanet()`, because the land's detail depends on the distance to the seabed:
over deep water the sea next to a swimmer would be coarse. `WaterMesher` builds the requested `WaterPatch`es. A patch
with no water has no vertices but still counts as resident.

## What the renderer has to do

1. Keep one `LodSelector` and resident set for water. Report `{seaLevel, seaLevel}` for every resident patch.
2. Upload `WaterPatch::vertices` (48 bytes each, `WaterVertex`). Draw with `patchIndices(cells)`; the first
   `6 cells^2` indices are the surface, the rest skirts that a see-through pass can leave out.
3. Each frame fill a `shader::WaterWaves` with `waterWaves(seconds, surfaceGravity)`. Use the same `seconds` as the
   game passes to `waterAt`.
4. Per patch, pass the origin twice: `waterWrap(origin)` (double, then float) for wave phase, and the plain float
   origin for the radial direction.
5. In the vertex shader call `terrain::morphFactor` (the terrain port) with elevation = `seaLevel` and the distance
   to the unmorphed vertex, then `waterVertex()` with `spacing = WaterPatch::spacing`.
6. For per-pixel normals, `waterWaves()` can be called in the fragment shader with `spacing` = the pixel's size.

Two vertices that meet after morphing move alike, so there are no cracks between levels.

## Not done

- Rivers and lakes (waiting for a water level per place from planet generation).
- Water over land: no run-up, foam or wakes. No underwater view.
- The sea's waves do not push anything yet; buoyancy belongs to flight and physics.
