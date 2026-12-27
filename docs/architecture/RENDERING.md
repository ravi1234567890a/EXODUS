# Terrain, materials, textures, shadows and air

What the renderer does today, and what it does not do yet. Interfaces are documented in the headers named below.

## A frame

`Renderer::render` turns a `RenderScene` into an image with these passes:

1. **cull** (compute): tests every mesh and terrain patch against the camera and the four shadow cascades, and writes
   indirect draw commands.
2. **sun shadows**: draws the survivors into the four quarters of one 4096x4096 depth atlas.
3. **opaque**: draws meshes and terrain with physically based lighting into an HDR image.
4. **ambient occlusion** (compute, half size), then **water**: draws the sea over the land and its bed.
5. **clouds** (compute, half size), then **atmosphere** (compute): puts the sky, haze and clouds over the picture.
6. Scene hooks.
7. **anti-aliasing** (compute): blends the picture with the frames before it.
8. Debug lines, which are not shifted or blended.
9. Tone mapping, overlay, present.

The CPU issues at most two indirect draws per view, ten in all, however many objects there are.

## Terrain (`render/terrain_renderer.h`)

- `upload` packs a `TerrainPatch` into 28 bytes per vertex instead of 60. A 64-cell patch takes 123 KiB, so the terrain
  team's estimate of 2,300 resident patches needs about 275 MiB.
- Positions keep 16 bits per axis over the patch's bounding radius. The rounding is far smaller than the skirts.
- `shaders/terrain_vertex.glsl` is a port of `terrain::morphFactor`. `tests/gpu/terrain_vertex_test.cpp` runs both on
  the same input. Change them together.
- Patches behind the horizon are not drawn, but still cast shadows.
- Removed patches are reused once no frame in flight reads them, and empty blocks go back to the driver.

## Terrain materials (`shaders/terrain.frag`)

`assets/terrain/earthlike.biomes` gives every biome a material for level and one for steep ground.

- **Projection.** Textures are projected along the planet's three axes, so there are no seams or poles. Coordinates are
  reduced modulo 4096 m in double precision, which keeps texels sharp far from the planet's centre. Tile sizes are
  rounded (by at most 7 %) to repeat a whole number of times in that length.
- **Blending.** Materials blend by height map: sand fills the gaps between stones. Far away, where stones are smaller
  than a pixel, this turns into plain blending.
- **Repetition.** Textures are enlarged four times, then again, as distance grows, and the sizes cross-fade.
- **Cost.** Height maps are read first, and materials that do not show are skipped. How long this takes on a real GPU
  is not known yet.

From the audit: slope selection and axis projection were kept, and its second, larger texture copy became the
enlargement with distance. Its albedo-only lighting was not.

## Texture streaming (`render/texture_streamer.h`)

- Every texture is first loaded at 128 pixels, then at the size its nearest use needs.
- `planTextures` divides the budget (2 GiB, or a quarter of the GPU's memory if that is less). It is a plain function
  with its own tests.
- Changing size reads the file again on a worker and replaces the whole texture; old and new exist together briefly.
- A missing file leaves the material a plain colour and logs one warning.
- Size is chosen per material from distance, not measured by the GPU. A hidden object still counts as near.

## Shadows (`render/shadows.h`)

- Four cascades, 2048 texels each, out to 4 km. The distance grows with altitude, to about 500 km.
- Cascades keep their size when the camera turns, and move in whole texels, so edges do not crawl.
- Casters towards the sun are never cut off (depth clamp).
- Night and the planet's own shadow in space come from the horizon angle, computed per pixel. Shadow maps cannot
  provide them, because the far side of the planet is not drawn.

## Atmosphere (`shaders/atmosphere.glsl`)

Rayleigh, Mie and ozone scattering after Hillaire (2020). `RenderScene::atmosphere` defaults to Earth's air, and a
scene with terrain gets it without further setup.

- Three small tables (transmittance, multiple scattering, sky light on level ground) are computed when the air changes.
- A full-screen pass marches each pixel's ray, up to 40 steps, so one method covers the sky, haze and the view from
  space. There is no half-resolution or sky-view table yet; its cost on a real GPU is not known.
- Surfaces get sunlight filtered by the air and sky light from the table. The sky light is uniform over directions, and
  terrain does not shade the air.

## Ocean (`render/water_renderer.h`, `shaders/water.frag`)

The waves and patches come from `engine/terrain/water.h`; see [OCEAN.md](OCEAN.md). Water patches are culled on the CPU
and drawn one by one, nearest first, without their skirts.

- Reflection by Fresnel's law: the sky is marched along the mirrored ray, and the sun glints with a GGX lobe that
  broadens where waves are smaller than a pixel.
- The bed shows through with absorption by depth, red first, using dual-source blending.
- No view from under water, foam, wakes, screen-space reflections or refraction bending yet. The waves cast no shadows.

## Anti-aliasing (`shaders/antialias.comp`)

Temporal anti-aliasing. Each frame the projection is shifted by a fraction of a pixel (16 positions of the Halton
sequence), and the result is blended with the last one: a tenth of the new frame. The last result is read where the
surface was then, found from the depth buffer and the camera's motion, with Catmull-Rom filtering. It is limited to the
colours now around the pixel, which removes what has newly appeared.

- `RenderSettings::antiAliasing` turns it off; the debug overlay has the checkbox. It is also off in debug views.
- Memory: two HDR images of the screen's size, 8 bytes a pixel each: 63 MiB at 2560x1600. One compute pass; its time on
  a real GPU has not been measured.
- Only the camera's motion is followed. Things that move by themselves (the ship, creatures, waves) are limited to the
  colours around them instead, so they can look softer or faintly smeared while they move. They need their own motion
  vectors, which are not written yet.

## Clouds (`shaders/clouds.comp`)

A layer around the planet, 1.5 to 4.5 km up by default (`RenderScene::clouds`, `CloudDesc`), in scenes that have air.
Density is computed where it is sampled from value noise. Climate and weather, twisted into swirls, and groups of clouds
over about 24 km decide where clouds are; a second noise decides how high they tower; rounded lumps about a kilometre
across and finer creases shape their surface. Seen from space, where a pixel holds many clouds and gaps, they are thinned
so that fringes show the ground through. No textures are used, made or shipped. Each ray takes up to 96 steps, with 6
more towards the sun from each step inside a cloud. Sunlight is added in three octaves of scattering plus an even glow
for the rest, and the sky light comes from the atmosphere's table. The air between camera and cloud hazes it. Octaves
finer than a pixel are averaged out, in the lighting too, or distant clouds turn grainy.

- `RenderSettings::clouds` turns them off; the debug overlay has the checkbox. They are off in debug views.
- Traced at half the width and height into one HDR image (8 MiB at 2560x1600), enlarged with the depth buffer in mind.
  The step offsets change every frame and anti-aliasing averages them; without it they stay fixed and show as grain.
- The time on a real GPU has not been measured. The pass is probably the most expensive one added so far.
- Clouds shade the ground (`shaders/cloud_cover.glsl`): each lit pixel reads the wide shape of the layer towards the
  sun, loses up to three quarters of its sunlight and gains some sky light. Its cost on a real GPU is not measured.
- Not yet: weather that follows biomes.

## Grade and wind

`RenderScene::grade` (`ColorGrade`: tint, saturation, shadow lift) is applied with the tone curve; `PlanetView` picks it
for each kind of sky. Leaves and blades (cut-out, two-sided materials) sway in `shaders/wind.glsl`, in the picture and
in the shadows. Wind has no motion vectors, so it may smear slightly under anti-aliasing.

## Night

Where the sun is below the horizon of a planet with air, a constant night-sky light (`kNightSky` in `atmosphere.glsl`)
stands for starlight and moonlight. It is far brighter than the real thing, which the daylight exposure would show as
black. Stars are computed per pixel from a grid of directions, turn about the planet's axis with the sun, and fade where
the sky is brighter than they are. They are not the stars of the game's star system.

## Ambient occlusion (`shaders/occlusion.comp`)

Ground-truth ambient occlusion (Jimenez et al. 2016): two slices of six samples each side per pixel at half size, with
normals rebuilt from the depth buffer. The sample pattern repeats every 4x4 pixels and moves every frame; the air pass
averages over it, weighted by depth, as it enlarges the result. Surface shaders leave in the HDR image's alpha the share
of each pixel's light that came from the surroundings, and only that share is dimmed, so sunlight is not. Because it is
a share of brightness, the small difference in colour between sun and sky light is not kept apart.

- `RenderSettings::ambientOcclusion` turns it off and `occlusionRadius` (2 m) sets how far it looks; the debug overlay
  has the checkbox. It is off in debug views, and the sea takes none.
- Memory: one 8-bit image at half size, 1 MiB at 2560x1600. Not timed on a real GPU.
- Screen space only: what is off screen or behind the nearest surface does not occlude.

The anti-aliasing, cloud and occlusion switches are read from `settings.ini` (`graphics.anti_aliasing`,
`graphics.clouds`, `graphics.ambient_occlusion`) and saved there when changed in the overlay.

## Not implemented

- Volumetric shadows in the air, moonlight from the moon's real place and phase, and a real star chart.

- Bounced light beyond one constant ground colour: interiors and hollows are dim.
- Screen-space reflections, global illumination, ray tracing, upscaling.
- Motion vectors of moving objects (see Anti-aliasing).
- Displacement. Height maps only steer blending; `Material::heightMetres` is passed to the GPU but unused.
- Soft shadow edges that widen with distance from the caster.

## Checking

`exodus_gpu_tests` renders small pictures headlessly and checks pixels: where a shadow falls, that terrain has no holes
from 2 m to 400 km up, that normal maps tilt the right way on all six sides of the planet, and streaming within its
budget, and the colour of the sky by day, at sunset, at night and from space. They run on a software Vulkan driver, so they say nothing about speed.
