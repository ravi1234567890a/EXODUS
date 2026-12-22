# Asset licenses

Every external asset the project uses is listed here. The texture table is generated from
`assets/external/textures.json`, so edit that file and run
`python tools/assets/fetch_textures.py --licenses`.

## Status

The "Looked at" column gives the date a set was downloaded, checked and viewed. "Not yet" means it was
chosen from the source's own metadata only, and nothing about the images is confirmed.
`assets/external/textures.lock.json` records the exact files that were downloaded.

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
| Asset | Source | Author | License | Biome or area | Intended use | Resolution | Looked at |
|---|---|---|---|---|---|---|---|
| [dense_sand](https://polyhaven.com/a/dense_sand) | Poly Haven | Dimitrios Savva | CC0-1.0 | coast | Dry beach sand, near ground | 2K | 2026-12-22 |
| [damp_beach_sand_02](https://polyhaven.com/a/damp_beach_sand_02) | Poly Haven | Dimitrios Savva | CC0-1.0 | coast | Wet sand at the waterline | 2K | 2026-12-22 |
| [ganges_river_pebbles](https://polyhaven.com/a/ganges_river_pebbles) | Poly Haven | Amal Kumar | CC0-1.0 | coast | River beds and pebble beaches | 2K | 2026-12-22 |
| [aerial_beach_01](https://polyhaven.com/a/aerial_beach_01) | Poly Haven | Rob Tuytel | CC0-1.0 | coast | Rippled sand, mid-distance layer | 2K | 2026-12-22 |
| [sandy_gravel_02](https://polyhaven.com/a/sandy_gravel_02) | Poly Haven | Dario Barresi | CC0-1.0 | desert | Desert floor, near ground | 2K | 2026-12-22 |
| [red_laterite_soil_stones](https://polyhaven.com/a/red_laterite_soil_stones) | Poly Haven | Amal Kumar | CC0-1.0 | desert | Red stony soil, near ground | 2K | 2026-12-22 |
| [cracked_red_ground](https://polyhaven.com/a/cracked_red_ground) | Poly Haven | Amal Kumar | CC0-1.0 | desert | Cracked red clay flats | 2K | 2026-12-22 |
| [mud_cracked_dry_riverbed_002](https://polyhaven.com/a/mud_cracked_dry_riverbed_002) | Poly Haven | Dario Barresi, Dimitrios Savva | CC0-1.0 | desert | Dry lake and river beds | 2K | 2026-12-22 |
| [cliff_side](https://polyhaven.com/a/cliff_side) | Poly Haven | James Ray Cock, Jenelle van Heerden, Dario Barresi | CC0-1.0 | desert | Layered orange cliffs, steep slopes | 2K | 2026-12-22 |
| [rock_face](https://polyhaven.com/a/rock_face) | Poly Haven | Greg Zaal, Dario Barresi | CC0-1.0 | desert | Red-brown canyon walls | 2K | 2026-12-22 |
| [rock_boulder_cracked](https://polyhaven.com/a/rock_boulder_cracked) | Poly Haven | Dario Barresi, Dimitrios Savva | CC0-1.0 | desert | Scattered desert boulders | 2K | 2026-12-22 |
| [coast_sand_rocks_02](https://polyhaven.com/a/coast_sand_rocks_02) | Poly Haven | Rob Tuytel | CC0-1.0 | grassland | Grass and rock, mid-distance layer | 2K | 2026-12-22 |
| [grass_ground](https://polyhaven.com/a/grass_ground) | Poly Haven | Charlotte Baglioni | CC0-1.0 | grassland | Worn grass on soil, near ground | 2K | 2026-12-22 |
| [brown_mud_leaves_01](https://polyhaven.com/a/brown_mud_leaves_01) | Poly Haven | Rob Tuytel | CC0-1.0 | forest | Forest soil with clover, near ground | 2K | 2026-12-22 |
| [forest_leaves_03](https://polyhaven.com/a/forest_leaves_03) | Poly Haven | Rob Tuytel, Dimitrios Savva | CC0-1.0 | forest | Dense leaf litter, near ground | 2K | 2026-12-22 |
| [rock_face_03](https://polyhaven.com/a/rock_face_03) | Poly Haven | Dario Barresi, Rico Cilliers | CC0-1.0 | mountain | Brown mountain rock, steep slopes | 2K | 2026-12-22 |
| [lichen_rock](https://polyhaven.com/a/lichen_rock) | Poly Haven | Rico Cilliers | CC0-1.0 | mountain | Weathered rock with lichen, boulders | 2K | 2026-12-22 |
| [rocks_ground_01](https://polyhaven.com/a/rocks_ground_01) | Poly Haven | Rob Tuytel | CC0-1.0 | mountain | Scree and talus slopes | 2K | 2026-12-22 |
| [aerial_rocks_02](https://polyhaven.com/a/aerial_rocks_02) | Poly Haven | Rob Tuytel | CC0-1.0 | mountain | Mossy cliffs, far-distance layer | 2K | 2026-12-22 |
| [marble_cliff_05](https://polyhaven.com/a/marble_cliff_05) | Poly Haven | Amal Kumar | CC0-1.0 | mountain | Bare fractured cliffs, mid-distance layer | 2K | 2026-12-22 |
| [snow_03](https://polyhaven.com/a/snow_03) | Poly Haven | Rob Tuytel | CC0-1.0 | snow | Thin, melting snow over soil at the snow line | 2K | 2026-12-22 |
| [dark_rock](https://polyhaven.com/a/dark_rock) | Poly Haven | Amal Kumar | CC0-1.0 | volcanic | Dark layered lava rock, steep slopes | 2K | 2026-12-22 |
| [dark_rock_02](https://polyhaven.com/a/dark_rock_02) | Poly Haven | Amal Kumar | CC0-1.0 | volcanic | Dark stratified rock, flats and boulders | 2K | 2026-12-22 |
| [gravel_stones](https://polyhaven.com/a/gravel_stones) | Poly Haven | Amal Kumar | CC0-1.0 | volcanic | Dark cinder gravel, near ground | 2K | 2026-12-22 |
| [moon_01](https://polyhaven.com/a/moon_01) | Poly Haven | Greg Zaal, Rico Cilliers, Jenelle van Heerden, Dario Barresi | CC0-1.0 | crater | Regolith on crater floors and airless moons | 2K | 2026-12-22 |
| [moon_meteor_01](https://polyhaven.com/a/moon_meteor_01) | Poly Haven | Greg Zaal, Rico Cilliers, Jenelle van Heerden | CC0-1.0 | crater | Impact debris around craters | 2K | 2026-12-22 |
| [pine_bark](https://polyhaven.com/a/pine_bark) | Poly Haven | Dimitrios Savva | CC0-1.0 | vegetation | Trunks, plated bark | 2K | 2026-12-22 |
| [bark_platanus](https://polyhaven.com/a/bark_platanus) | Poly Haven | Dimitrios Savva | CC0-1.0 | vegetation | Trunks, flaking plated bark | 2K | 2026-12-22 |
| [bark_willow_02](https://polyhaven.com/a/bark_willow_02) | Poly Haven | Charlotte Baglioni | CC0-1.0 | vegetation | Trunks, deeply fissured bark | 2K | 2026-12-22 |
| [blue_metal_plate](https://polyhaven.com/a/blue_metal_plate) | Poly Haven | Rob Tuytel | CC0-1.0 | spacecraft | Painted hull panels | 4K | 2026-12-22 |
| [metal_plate_02](https://polyhaven.com/a/metal_plate_02) | Poly Haven | Rob Tuytel | CC0-1.0 | spacecraft | Rust-worn metal panels near engines | 2K | 2026-12-22 |
| [Ground037](https://ambientcg.com/view?id=Ground037) | ambientCG | ambientCG | CC0-1.0 | grassland | Moss and leaf litter on soil, near ground | 2K | 2026-12-22 |
| [Moss001](https://ambientcg.com/view?id=Moss001) | ambientCG | ambientCG | CC0-1.0 | forest | Dense moss on ground, rock and trunks | 2K | 2026-12-22 |
| [Snow006](https://ambientcg.com/view?id=Snow006) | ambientCG | ambientCG | CC0-1.0 | snow | Compacted snow cover, near ground | 2K | 2026-12-22 |
| [LeafSet024](https://ambientcg.com/view?id=LeafSet024) | ambientCG | ambientCG | CC0-1.0 | vegetation | Broad leaves for tree and shrub cards | 2K | 2026-12-22 |
| [LeafSet029](https://ambientcg.com/view?id=LeafSet029) | ambientCG | ambientCG | CC0-1.0 | vegetation | Ivy leaves for vines and ground cover | 2K | 2026-12-22 |
| [LeafSet023](https://ambientcg.com/view?id=LeafSet023) | ambientCG | ambientCG | CC0-1.0 | vegetation | Light green leaves for shrub cards | 2K | 2026-12-22 |
| [Foliage008](https://ambientcg.com/view?id=Foliage008) | ambientCG | ambientCG | CC0-1.0 | vegetation | Grass blades for grass cards | 2K | 2026-12-22 |
| [Foliage007](https://ambientcg.com/view?id=Foliage007) | ambientCG | ambientCG | CC0-1.0 | vegetation | Small grass tufts for ground cards | 2K | 2026-12-22 |
| [DiamondPlate009](https://ambientcg.com/view?id=DiamondPlate009) | ambientCG | ambientCG | CC0-1.0 | spacecraft | Worn, dirty ramp floor | 2K | 2026-12-22 |
| [Metal063](https://ambientcg.com/view?id=Metal063) | ambientCG | ambientCG | CC0-1.0 | spacecraft | Grey metal with light rust, landing gear and fittings | 2K | 2026-12-22 |
| [Fabric030](https://ambientcg.com/view?id=Fabric030) | ambientCG | ambientCG | CC0-1.0 | spacecraft | Plain dark cockpit seat fabric | 2K | 2026-12-22 |
<!-- END GENERATED TABLE -->
