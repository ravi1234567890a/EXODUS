# External textures

`textures.json` lists every texture set. The images themselves are not committed.

    python tools/assets/fetch_textures.py --dry-run
    python tools/assets/fetch_textures.py

Files land in `source/<id>/<id>_<map>.<ext>`. Commit `textures.lock.json` after a download: it holds
the SHA-256 of every file, and later downloads must match it. Poly Haven files are also checked
against the MD5 that Poly Haven publishes. ambientCG publishes no checksum, so its first download is
checked by size only.

## Checking what was downloaded

    python tools/assets/check_textures.py

This needs numpy and Pillow. It checks size, bit depth, that normal maps agree with their height maps
in the OpenGL convention, that natural materials have an empty metallic channel, and that the maps
tile. It cannot tell a clean texture from one with footprints in it, so view each new set as well,
then set `inspected` in `textures.json` to the date. Leave it null until then.

## Building the engine's textures

    pip install -r tools/assets/requirements.txt
    python tools/assets/build_textures.py

This writes `assets/textures/<id>/{albedo,normal,orm,height}.ktx2` (not committed, about 860 MB for all
sets) and `assets/materials/<id>.material` (committed). A second run only rebuilds sets whose sources
changed. The engine reads the files with `loadKtx2` in `engine/assets/ktx2.h`, which can load just the
small mipmaps first.

- Color mipmaps are averaged in linear light, and normals are brought back to unit length at every level.
- Leaf and grass sets carry their mask in the alpha of `albedo`. Color is extended past the leaf edges,
  so there are no pale halos, and thin blades keep their coverage in small mipmaps. Test alpha at 0.5.
- `height_metres` is an estimate: the range at which the height map's slopes best match the normal map.
  No source states it. Five sets also have an assumed `tile_metres`, which the material file marks.
- The `scattering` maps of the leaf sets are not converted yet, because materials have no slot for them.

## Sets that were tried and rejected

| Set | Why |
|---|---|
| `snow_01`, `snow_02`, `snow_04`, `snow_05` | Footprints, repeated dark marks, plough furrows, tire tracks |
| `aerial_sand` | Tire tracks |
| `sand_03` | Relief looks trampled |
| `forrest_ground_01` | Small white litter that looks like cigarette ends |
| `forest_leaves_02` | Smudged blending and a grid when tiled |
| `gray_rocks` | Fallen maple leaves, wrong above the tree line |
| `burned_ground_01` | Covered in pine needles, wrong for a volcanic area |
| `palm_tree_bark` | Cut marks that repeat on every tile |
| `aerial_grass_rock` | Obvious repeat, off color |
| `Snow014` | Grass tufts showing through, which repeat on every tile |
| `Snow011`, `Snow013` | Footprints and tire tracks |
| `Foliage005` | Only three wide blades, and normals that do not match its height map |
| `Fabric083` | Checkered cloth, wrong for a cockpit |

`Snow006` is the only photographed snow found on either site that is both clean and bright. Vary it in
the terrain shader, because there is no second set to blend it with.

## Why the images are not in Git

One copy of all the sets is over 1.5 GB. GitHub's free Git LFS allowance is 10 GiB of storage and
10 GiB of downloads a month for the whole account, so a handful of clones would use it up.

## Notes on the source files

- Normal maps use the OpenGL convention (+Y up), and so does the engine.
- `arm` is packed: R is ambient occlusion, G roughness, B metallic. Poly Haven sets use it, and
  ambientCG sets have separate files.
- Height is 16-bit in most sets but 8-bit in `aerial_beach_01`, `coast_sand_rocks_02`, `lichen_rock`,
  `rocks_ground_01`, `aerial_rocks_02` and `snow_03`. Use those for blending, not for strong
  displacement, where the steps would show.
- `damp_beach_sand_02` is as rough as dry sand (0.91), so wetness has to come from the shader.
- `DiamondPlate009` is mostly covered in dirt, so its metalness map is nearly black by design.
- `color` is sRGB. Every other map is linear.
- `tile_m` is the real-world width of one repeat in meters, or null where the source gives none.
  ambientCG does not state a unit; its values are read as centimeters.
- Sets with a `tile_m` of 15 or more are aerial captures for distant layers, not near ground.
- 2K over a 2 m repeat is about 1 mm per texel. At 2560x1600 with a 60 degree horizontal view, one
  pixel covers about 0.8 mm at 1.7 m, so 2K is close to one texel per pixel at eye height. The
  painted hull is 4K because the player sees it from closer.
- Estimated VRAM for one 2K set with mipmaps is 20 MB (BC7 color, BC5 normal, BC7 arm, BC4 height)
  and 78 MB at 4K.

## Models

`models.json` lists the 3D models. `models.lock.json` records their hashes.

    python tools/assets/fetch_models.py     # about 170 MB into assets/external/source/models/
    python tools/assets/build_models.py     # about 4 minutes; writes assets/models and model textures

`engine/assets/model.h` loads the `.emodel` files. Each has one or more variants with levels of detail.
Levels of cut-out plants keep every n-th leaf and enlarge it, so their error values are estimates.

Things to know before placing them:

- `flower_gazania` is marked opaque by its source but comes with a mask; we treat it as cut-out.
- The colour maps in the glTF files are JPEG, so the mask is the separate alpha map.
- `tree_stump_01` includes a patch of ground around the stump.
- Distant levels of `wild_rooibos_bush` look noticeably thinner than the full bush.

### Craft built in code

Poly Haven has no spacecraft, hover bikes or creatures (checked 2026-12-23; its only ships are sailing
ships). `python tools/assets/build_craft.py` therefore builds the player ship, the three wrecks and the hover
bike from shapes, surfaced with the scanned metal and fabric sets through `assets/materials/craft_*.material`.
Doors and things to use are listed in `assets/models_anchors.ini`. The ship's `hull` and `gear` variants share
its origin, so hide `gear` when it is up. There is no collision mesh yet. Creatures are not made.

## The desert planet's ground

All from Poly Haven, CC0; authors and links are in `ASSET_LICENSES.md`. Nothing is generated: the `dune_red_*`
materials tint a photographed set so that they sit together, all at about 2 m a repeat like the home planet's ground.

| Ground (`terrain/desert.biomes`) | Texture set | Tint |
|---|---|---|
| Dunes | `dense_sand` | rust (`dune_red_sand`) |
| Stony plain | `red_laterite_soil_stones` | a little lighter (`dune_red_stony`) |
| Scree | `rocks_ground_01` | rust, as it is grey (`dune_red_scree`) |
| Dry lake beds | `cracked_red_ground` | pale (`dune_red_clay`) |
| Steep ground | `cliff_side` | none |

The hull is `blue_metal_plate`, replacement panels `rusty_metal_sheet` and trim `rusty_metal_03` (2026-12-26). They replaced flat
tints over `Metal063`, which looked like plain plastic in the game. `green_metal_rust` was tried beside the blue plate and read
flatter. ambientCG's painted metals were not used: they are fully procedural.

## The ice moon's ground

All CC0 (Poly Haven and ambientCG); authors and links are in `ASSET_LICENSES.md`. Nothing is generated: the `ice_*`
materials tint a photographed set. Neither source has a photographed ice surface (ambientCG's ice is made in software),
so the frozen sea is a finely veined pale stone tinted blue-white.

| Ground (`terrain/ice.biomes`) | Texture set | Tint |
|---|---|---|
| Snowfields | `Snow006` | none |
| Frozen sea | `marble_cliff_05` | blue-white (`ice_sheet`) |
| Moraine and rock flats | `snow_03` | none |
| Steep ice | `marble_cliff_05` | cold grey (`ice_cliff`) |
| Bare rock of the ranges | `dark_rock_02` | cold (`ice_rock`) |
