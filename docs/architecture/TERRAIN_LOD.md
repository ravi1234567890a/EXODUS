# Spherical terrain and LOD

Owner: Terrain and LOD. Code: `engine/terrain`. Tests: `tests/unit/terrain_*`.

| File | Job |
|---|---|
| `topology` | Neighbours of a patch across all cube edges and corners; distance to a patch |
| `patch_mesher` | Turns a `PlanetSurface` into patch meshes; measures the error of each level |
| `lod` | Picks the patches to draw and to request, and the blend of every vertex |

## Patches

A planet is six cube faces, each the root of a quadtree (`world/patch.h`). A patch is a grid of 64 × 64 cells at any
level, so detail doubles with each level. On a planet of 1,500 km radius, level 0 has 37 km between vertices and level
17 has 0.28 m.

Directions on shared edges are bit-identical from either side, whatever the face or level. Everything below relies on
it. The poles lie in the middle of faces 2 and 3 and need no special treatment.

Each level samples terrain only down to wavelengths of two vertex spacings, so distant terrain does not alias. Heights
at one place therefore differ slightly between levels, and the blend below moves every vertex, not only the new ones.
Normals come from the surface's own gradient, so they agree across patches and faces.

## Choosing levels

`estimateLevelErrors` measures, per level, how far its mesh lies from the full-detail surface. It takes the value that
99% of random places stay within: with the maximum, a few cliffs would set the detail of the whole planet. An error
of `e` metres seen from `d` metres covers `e × pixelsPerRadian / d` pixels. A level may be used from the distance at
which that falls to `LodSettings::pixelError`.

**LOD distance** is `max(h, clearance)`, with `h` measured along the reference sphere, and `clearance` the height of the
camera above the terrain around it. It never exceeds the true distance, so the pixel limit holds for every patch below
the maximum level, for the 99% of places the errors cover. It also needs no heights of patches that do not exist yet.

Errors are per level, not per patch: flat plains get as many triangles as mountains at the same distance. This is what
makes the blend a function of distance alone. Local errors could save triangles later, at the cost of that simplicity.

## Blending and cracks

Every vertex stores the offset to its parent's surface. Over the last quarter of a level's range the vertex moves along
that offset, so a patch already looks exactly like its parent when the parent replaces it.

Where two levels meet, two things hold: the finer side is fully blended and the coarser side has not started. Ranges
are spaced to guarantee it: each level's blend starts at least one patch diameter beyond the next finer range. The same
spacing keeps touching patches within one level of each other.

That covers a scene where every patch is ready. While patches are still being generated, `DrawnPatch::edges` and
`corners` limit the blend so that all patches at an edge agree: fully blended against a coarser neighbour, unblended
against a finer one. A patch that arrives late starts fully blended and fades in over `fadeSeconds`.

A parent stays on screen until all four children are ready, so there is never a hole.

Each patch also has a skirt that reaches 2% of a cell down and 2% outward, under its neighbour. The GPU keeps 16 bits
per axis over a patch, so two patches round a shared vertex differently; the skirt covers the sliver between them,
which a skirt hanging straight down cannot do when seen from above.

While detail is on its way, a coarse mesh can lie above the true ground. A camera or ship near the ground must stay
above `PlanetTerrain::drawnElevation`, or the player looks out from under the terrain.

## For the renderer

- Draw `LodFrame::drawn` with one shared index buffer, `patchIndices(cells)`.
- The vertex shader must reproduce `morphFactor`, then add `morphOffset × factor` to the position and blend the normal
  towards `morphNormal`. `gridPoint` gives the grid position of a vertex index, skirts included.
- `aboveHorizon` is false for patches hidden by the planet's curve. Frustum culling is the renderer's job.

## For streaming

- `LodFrame::requests` lists everything that should be resident, most urgent first. Priority is the error in pixels
  that stays on screen without the patch.
- Never evict `inUse` patches: they are drawn, or are ancestors needed for merging.
- `group` marks siblings. Fewer than four are of no use.

## For gameplay

LOD never decides where things are. Ask `PlanetSurface::sample(direction, 0)` for the full-detail height and normal;
it does not depend on the view or the graphics settings.

## Measured on 2026-12-22 and 23

One core of a cloud Xeon, optimised Linux build, the Earth-like planet of 1,500 km radius, 64 cells, 17 levels, 1.5
pixels of error on a view 1,600 pixels high. No GPU was involved, and these are not results for the target laptop.

| Camera height | Patches drawn | Above the horizon | Kept in memory | Selection per frame |
|---|---|---|---|---|
| 3,000 km | 96 | 47 | 126 | 0.07 ms |
| 10 km | 1,158 | 732 | 1,542 | 1.0 ms |
| 2 m | 1,722 | 1,257 | 2,294 | 1.6 ms |

Building a patch takes 5 to 6 ms at the median on a core with AVX2, nearly all of it terrain noise. That is with the
batched planet code of commit 51ba9d6, which is not on `main` yet; the same machine needed 20 to 38 ms for one sample at a time. Loading a ground view from nothing is
therefore about 13 seconds of work for one core. 1,257 patches are 10 million triangles
before frustum culling. At these settings the patch spacing rule, not the pixel error, sets the count.

## Limits today

- No shader or GPU path yet: patches are built and checked on the CPU only.
- Steep cliffs, the 1% above, can show more than `pixelError` pixels of error at a distance.
- After a jump of the camera (teleport), one visible change of detail is possible.
- Terrain is a height field: no caves or overhangs.
