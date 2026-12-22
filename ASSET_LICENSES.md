# Asset licenses

Every external asset the project uses is listed here. The texture table is generated from
`assets/external/textures.json`, so edit that file and run
`python tools/assets/fetch_textures.py --licenses`.

## Status

The sets below are selected but have not been downloaded or looked at yet. They were chosen from the
sources' own metadata: descriptions, tags, physical size and the list of maps. Once
`assets/external/textures.lock.json` exists, it records the exact files that were downloaded.

## Rules

- Image textures come from an external source. None are AI-generated or made by our code.
- ambientCG labels some materials "fully procedural". They are legitimate CC0 assets, but we leave
  them out because they are computer-generated rather than captured.
- No asset is added without a source, a license, an author and an intended use.

## Sources

License pages were checked on 2026-12-22.

| Source | License | Raw files in a public repository | Attribution | Decision |
|---|---|---|---|---|
| [Poly Haven](https://polyhaven.com/license) | CC0 | Allowed | Not required for the assets. A product that uses the live API must credit Poly Haven. | Used |
| [ambientCG](https://docs.ambientcg.com/license) | CC0 1.0 | Allowed | Not required | Used |
| [Quixel Megascans, through Fab](https://www.fab.com/eula?lang=en) | Fab Standard License | Not allowed: no standalone redistribution. Sharing is limited to collaborators, for example in a private repository. | See the license | Not used, because this repository is public |

The game only ships downloaded files and never calls the Poly Haven API, so no credit is
required. We plan to credit both sources in the game anyway.

## Textures

<!-- BEGIN GENERATED TABLE: tools/assets/fetch_textures.py --licenses -->
| Asset | Source | Author | License | Biome or area | Intended use | Resolution |
|---|---|---|---|---|---|---|
| [sand_03](https://polyhaven.com/a/sand_03) | Poly Haven | Charlotte Baglioni | CC0-1.0 | coast | Dry beach sand, near ground | 2K |
| [damp_beach_sand_02](https://polyhaven.com/a/damp_beach_sand_02) | Poly Haven | Dimitrios Savva | CC0-1.0 | coast | Wet sand at the waterline | 2K |
| [coast_sand_rocks_02](https://polyhaven.com/a/coast_sand_rocks_02) | Poly Haven | Rob Tuytel | CC0-1.0 | coast | Rocky shore, mid-distance layer | 2K |
| [ganges_river_pebbles](https://polyhaven.com/a/ganges_river_pebbles) | Poly Haven | Amal Kumar | CC0-1.0 | coast | River beds and pebble beaches | 2K |
| [sandy_gravel_02](https://polyhaven.com/a/sandy_gravel_02) | Poly Haven | Dario Barresi | CC0-1.0 | desert | Desert floor, near ground | 2K |
| [red_laterite_soil_stones](https://polyhaven.com/a/red_laterite_soil_stones) | Poly Haven | Amal Kumar | CC0-1.0 | desert | Red stony soil, near ground | 2K |
| [cracked_red_ground](https://polyhaven.com/a/cracked_red_ground) | Poly Haven | Amal Kumar | CC0-1.0 | desert | Cracked red clay flats | 2K |
| [mud_cracked_dry_riverbed_002](https://polyhaven.com/a/mud_cracked_dry_riverbed_002) | Poly Haven | Dario Barresi, Dimitrios Savva | CC0-1.0 | desert | Dry lake and river beds | 2K |
| [cliff_side](https://polyhaven.com/a/cliff_side) | Poly Haven | James Ray Cock, Jenelle van Heerden, Dario Barresi | CC0-1.0 | desert | Layered orange cliffs, steep slopes | 2K |
| [rock_face](https://polyhaven.com/a/rock_face) | Poly Haven | Greg Zaal, Dario Barresi | CC0-1.0 | desert | Red-brown canyon walls | 2K |
| [rock_boulder_cracked](https://polyhaven.com/a/rock_boulder_cracked) | Poly Haven | Dario Barresi, Dimitrios Savva | CC0-1.0 | desert | Scattered desert boulders | 2K |
| [grass_ground](https://polyhaven.com/a/grass_ground) | Poly Haven | Charlotte Baglioni | CC0-1.0 | grassland | Worn grass on soil, near ground | 2K |
| [aerial_grass_rock](https://polyhaven.com/a/aerial_grass_rock) | Poly Haven | Rob Tuytel | CC0-1.0 | grassland | Grass and rock, mid-distance layer | 2K |
| [forest_leaves_02](https://polyhaven.com/a/forest_leaves_02) | Poly Haven | Rob Tuytel | CC0-1.0 | forest | Mossy forest floor, near ground | 2K |
| [forrest_ground_01](https://polyhaven.com/a/forrest_ground_01) | Poly Haven | Rob Tuytel | CC0-1.0 | forest | Forest floor with dry grass and litter | 2K |
| [rock_face_03](https://polyhaven.com/a/rock_face_03) | Poly Haven | Dario Barresi, Rico Cilliers | CC0-1.0 | mountain | Brown mountain rock, steep slopes | 2K |
| [lichen_rock](https://polyhaven.com/a/lichen_rock) | Poly Haven | Rico Cilliers | CC0-1.0 | mountain | Weathered rock with lichen, boulders | 2K |
| [gray_rocks](https://polyhaven.com/a/gray_rocks) | Poly Haven | Dimitrios Savva | CC0-1.0 | mountain | Scree and talus slopes | 2K |
| [aerial_rocks_02](https://polyhaven.com/a/aerial_rocks_02) | Poly Haven | Rob Tuytel | CC0-1.0 | mountain | Cliffs, far-distance layer | 2K |
| [snow_02](https://polyhaven.com/a/snow_02) | Poly Haven | Rob Tuytel | CC0-1.0 | snow | Smooth powder snow | 2K |
| [dark_rock](https://polyhaven.com/a/dark_rock) | Poly Haven | Amal Kumar | CC0-1.0 | volcanic | Dark layered lava rock, steep slopes | 2K |
| [dark_rock_02](https://polyhaven.com/a/dark_rock_02) | Poly Haven | Amal Kumar | CC0-1.0 | volcanic | Dark stratified rock, flats and boulders | 2K |
| [burned_ground_01](https://polyhaven.com/a/burned_ground_01) | Poly Haven | Rob Tuytel | CC0-1.0 | volcanic | Ash and charred soil | 2K |
| [moon_01](https://polyhaven.com/a/moon_01) | Poly Haven | Greg Zaal, Rico Cilliers, Jenelle van Heerden, Dario Barresi | CC0-1.0 | crater | Regolith on crater floors and airless moons | 2K |
| [moon_meteor_01](https://polyhaven.com/a/moon_meteor_01) | Poly Haven | Greg Zaal, Rico Cilliers, Jenelle van Heerden | CC0-1.0 | crater | Impact debris around craters | 2K |
| [pine_bark](https://polyhaven.com/a/pine_bark) | Poly Haven | Dimitrios Savva | CC0-1.0 | vegetation | Trunks, plated bark | 2K |
| [palm_tree_bark](https://polyhaven.com/a/palm_tree_bark) | Poly Haven | Dimitrios Savva, Rico Cilliers | CC0-1.0 | vegetation | Trunks, fibrous banded bark | 2K |
| [bark_willow_02](https://polyhaven.com/a/bark_willow_02) | Poly Haven | Charlotte Baglioni | CC0-1.0 | vegetation | Trunks, deeply fissured bark | 2K |
| [blue_metal_plate](https://polyhaven.com/a/blue_metal_plate) | Poly Haven | Rob Tuytel | CC0-1.0 | spacecraft | Painted hull panels | 4K |
| [metal_plate_02](https://polyhaven.com/a/metal_plate_02) | Poly Haven | Rob Tuytel | CC0-1.0 | spacecraft | Scorched and worn metal near engines | 2K |
| [Ground037](https://ambientcg.com/view?id=Ground037) | ambientCG | ambientCG | CC0-1.0 | grassland | Mossy green grass, near ground | 2K |
| [Moss001](https://ambientcg.com/view?id=Moss001) | ambientCG | ambientCG | CC0-1.0 | forest | Dense moss on ground, rock and trunks | 2K |
| [Snow014](https://ambientcg.com/view?id=Snow014) | ambientCG | ambientCG | CC0-1.0 | snow | Second snow layer to break up tiling | 2K |
| [LeafSet024](https://ambientcg.com/view?id=LeafSet024) | ambientCG | ambientCG | CC0-1.0 | vegetation | Broad leaves for tree and shrub cards | 2K |
| [LeafSet029](https://ambientcg.com/view?id=LeafSet029) | ambientCG | ambientCG | CC0-1.0 | vegetation | Ivy leaves for vines and ground cover | 2K |
| [LeafSet023](https://ambientcg.com/view?id=LeafSet023) | ambientCG | ambientCG | CC0-1.0 | vegetation | Light green leaves for shrub cards | 2K |
| [Foliage008](https://ambientcg.com/view?id=Foliage008) | ambientCG | ambientCG | CC0-1.0 | vegetation | Grass blades for grass cards | 2K |
| [Foliage005](https://ambientcg.com/view?id=Foliage005) | ambientCG | ambientCG | CC0-1.0 | vegetation | Grass and small plants for ground cards | 2K |
| [DiamondPlate009](https://ambientcg.com/view?id=DiamondPlate009) | ambientCG | ambientCG | CC0-1.0 | spacecraft | Ramp and interior floor | 2K |
| [Metal063](https://ambientcg.com/view?id=Metal063) | ambientCG | ambientCG | CC0-1.0 | spacecraft | Dark bare metal, landing gear and fittings | 2K |
| [Fabric083](https://ambientcg.com/view?id=Fabric083) | ambientCG | ambientCG | CC0-1.0 | spacecraft | Cockpit seat fabric | 2K |
<!-- END GENERATED TABLE -->
