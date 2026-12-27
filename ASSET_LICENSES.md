# Asset licenses

Every external asset the project uses is listed here. The tables are generated from manifests. The texture table comes from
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
| [rusty_metal_sheet](https://polyhaven.com/a/rusty_metal_sheet) | Poly Haven | Amal Kumar | CC0-1.0 | spacecraft | Weathered grey replacement panels | 2K | 2026-12-26 |
| [rusty_metal_03](https://polyhaven.com/a/rusty_metal_03) | Poly Haven | Amal Kumar | CC0-1.0 | spacecraft | Chipped yellow paint, hull trim | 2K | 2026-12-26 |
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

## Models

Generated from `assets/external/models.json` by `python tools/assets/fetch_models.py --licenses`.
All are Poly Haven scans or models under CC0, downloaded as glTF with 2K textures.
`assets/external/models.lock.json` records the exact files.

<!-- BEGIN GENERATED TABLE: tools/assets/fetch_models.py --licenses -->
| Asset | Source | Author | License | Biome | Intended use | Textures | Looked at |
|---|---|---|---|---|---|---|---|
| [namaqualand_boulder_02](https://polyhaven.com/a/namaqualand_boulder_02) | Poly Haven | Greg Zaal, Rico Cilliers | CC0-1.0 | desert | Large boulder | 2K | 2026-12-23 |
| [namaqualand_boulder_03](https://polyhaven.com/a/namaqualand_boulder_03) | Poly Haven | Jenelle van Heerden, Dario Barresi | CC0-1.0 | desert | Large boulder | 2K | 2026-12-23 |
| [namaqualand_boulder_05](https://polyhaven.com/a/namaqualand_boulder_05) | Poly Haven | Jenelle van Heerden, Dario Barresi | CC0-1.0 | desert | Small boulder | 2K | 2026-12-23 |
| [namaqualand_boulders_01](https://polyhaven.com/a/namaqualand_boulders_01) | Poly Haven | Greg Zaal, Jenelle van Heerden | CC0-1.0 | desert | Cluster of small rocks | 2K | 2026-12-23 |
| [boulder_01](https://polyhaven.com/a/boulder_01) | Poly Haven | Rico Cilliers | CC0-1.0 | grassland | Rounded boulder | 2K | 2026-12-23 |
| [rock_moss_set_01](https://polyhaven.com/a/rock_moss_set_01) | Poly Haven | Kless Gyzen | CC0-1.0 | forest | Mossy rock set | 2K | 2026-12-23 |
| [rock_face_01](https://polyhaven.com/a/rock_face_01) | Poly Haven | Dario Barresi | CC0-1.0 | mountain | Cliff piece for steep slopes | 2K | 2026-12-23 |
| [rock_face_02](https://polyhaven.com/a/rock_face_02) | Poly Haven | Dario Barresi, Rico Cilliers | CC0-1.0 | mountain | Cliff piece for steep slopes | 2K | 2026-12-23 |
| [namaqualand_cliff_01](https://polyhaven.com/a/namaqualand_cliff_01) | Poly Haven | Jenelle van Heerden, Rico Cilliers | CC0-1.0 | desert | Cliff landmark | 2K | 2026-12-23 |
| [fern_02](https://polyhaven.com/a/fern_02) | Poly Haven | Rob Tuytel, Rico Cilliers | CC0-1.0 | forest | Ground ferns | 2K | 2026-12-23 |
| [shrub_02](https://polyhaven.com/a/shrub_02) | Poly Haven | Rico Cilliers | CC0-1.0 | grassland | Large shrub | 2K | 2026-12-23 |
| [shrub_03](https://polyhaven.com/a/shrub_03) | Poly Haven | Rico Cilliers | CC0-1.0 | grassland | Low shrub | 2K | 2026-12-23 |
| [shrub_04](https://polyhaven.com/a/shrub_04) | Poly Haven | Rico Cilliers | CC0-1.0 | forest | Leafy saplings | 2K | 2026-12-23 |
| [wild_rooibos_bush](https://polyhaven.com/a/wild_rooibos_bush) | Poly Haven | James Ray Cock, Jenelle van Heerden | CC0-1.0 | desert | Dry bush | 2K | 2026-12-23 |
| [flower_gazania](https://polyhaven.com/a/flower_gazania) | Poly Haven | James Ray Cock, Jenelle van Heerden | CC0-1.0 | grassland | Flowers to scan | 2K | 2026-12-23 |
| [flower_ursinia](https://polyhaven.com/a/flower_ursinia) | Poly Haven | Jenelle van Heerden, Rico Cilliers | CC0-1.0 | grassland | Flowers to scan | 2K | 2026-12-23 |
| [grass_medium_02](https://polyhaven.com/a/grass_medium_02) | Poly Haven | Rico Cilliers | CC0-1.0 | grassland | Grass clumps | 2K | 2026-12-23 |
| [quiver_tree_02](https://polyhaven.com/a/quiver_tree_02) | Poly Haven | Dario Barresi, Rico Cilliers | CC0-1.0 | desert | Small tree and landmark | 2K | 2026-12-23 |
| [dead_tree_trunk_02](https://polyhaven.com/a/dead_tree_trunk_02) | Poly Haven | Jenelle van Heerden, Rico Cilliers | CC0-1.0 | forest | Fallen trunk | 2K | 2026-12-23 |
| [tree_stump_01](https://polyhaven.com/a/tree_stump_01) | Poly Haven | Rob Tuytel | CC0-1.0 | forest | Stump | 2K | 2026-12-23 |
| [island_tree_02](https://polyhaven.com/a/island_tree_02) | Poly Haven | Rob Tuytel, Rico Cilliers | CC0-1.0 | temperate forest | Broadleaf tree | 1K | 2026-12-23 |
| [jacaranda_tree](https://polyhaven.com/a/jacaranda_tree) | Poly Haven | Rob Tuytel, Rico Cilliers | CC0-1.0 | rainforest | Large broadleaf tree | 1K | 2026-12-23 |
| [fir_sapling_medium](https://polyhaven.com/a/fir_sapling_medium) | Poly Haven | Rob Tuytel, Rico Cilliers | CC0-1.0 | boreal forest | Pine or fir tree | 1K | 2026-12-23 |
| [namaqualand_stones_01](https://polyhaven.com/a/namaqualand_stones_01) | Poly Haven | Greg Zaal, Jenelle van Heerden | CC0-1.0 | desert | Pebbles | 1K | 2026-12-23 |
| [stone_01](https://polyhaven.com/a/stone_01) | Poly Haven | Dario Barresi, Rico Cilliers | CC0-1.0 | rock | Pebble | 1K | 2026-12-23 |
| [covered_car](https://polyhaven.com/a/covered_car) | Poly Haven | MP | CC0-1.0 | outpost | A vehicle under a tarpaulin, at the desert outpost | 1K | 2026-12-26 |
| [Barrel_01](https://polyhaven.com/a/Barrel_01) | Poly Haven | Jorge Camacho | CC0-1.0 | outpost | Fuel drum at the outposts | 1K | 2026-12-26 |
| [Barrel_02](https://polyhaven.com/a/Barrel_02) | Poly Haven | Jorge Camacho | CC0-1.0 | outpost | Fuel drum at the outposts | 1K | 2026-12-26 |
| [barrel_03](https://polyhaven.com/a/barrel_03) | Poly Haven | Serhii Khromov | CC0-1.0 | outpost | Fuel drum at the desert outpost | 1K | 2026-12-26 |
| [old_military_crate](https://polyhaven.com/a/old_military_crate) | Poly Haven | Jack Mavar | CC0-1.0 | outpost | Stores at the outposts | 1K | 2026-12-26 |
| [industrial_storage_cart](https://polyhaven.com/a/industrial_storage_cart) | Poly Haven | Jule Bielitz | CC0-1.0 | outpost | Stores cart at the outposts | 1K | 2026-12-26 |
| [barrel_stove](https://polyhaven.com/a/barrel_stove) | Poly Haven | MP | CC0-1.0 | outpost | Stove at the desert outpost | 1K | 2026-12-26 |
| [outdoor_table_chair_set_01](https://polyhaven.com/a/outdoor_table_chair_set_01) | Poly Haven | James Ray Cock | CC0-1.0 | outpost | Table and chairs at the desert outpost | 1K | 2026-12-26 |
| [old_military_compressor](https://polyhaven.com/a/old_military_compressor) | Poly Haven | Brian Speight | CC0-1.0 | outpost | Compressor at the moon camp | 1K | 2026-12-26 |
<!-- END GENERATED MODEL TABLE -->


## External sounds

Real recordings, all CC0, listed in `assets/external/sounds.json` and hashed in `sounds.lock.json`. The files
are downloaded and converted by `tools/assets/sounds.py`; no audio is committed. Those downloaded from Hugging Face
are clips of [FSD50K](https://zenodo.org/records/4060432) (Fonseca et al.), whose own metadata gives each clip's
licence and uploader; only clips marked CC0 are used.

<!-- BEGIN GENERATED SOUND TABLE -->
| Sound | Recording | Author | License | Use | Checked |
|---|---|---|---|---|---|
| wind | [Wind blowing in a field in Texas, USA](https://freesound.org/s/217506/) | felix.blume | CC0-1.0 | Wind | 2026-12-23 |
| engine_hum | [Mono 737 cabin noise at 10k feet](https://freesound.org/s/585510/) | itinerantmonk108 | CC0-1.0 | Ship engine, steady | 2026-12-23 |
| engine_whine | [F16 taxi](https://freesound.org/s/276295/) | Sandermotions | CC0-1.0 | Ship engine under thrust | 2026-12-23 |
| footstep_1 | [Footsteps_Gravel_Single_01](https://freesound.org/s/488073/) | BenDrain | CC0-1.0 | Footstep | 2026-12-23 |
| footstep_2 | [Footsteps_Gravel_Single_02](https://freesound.org/s/488070/) | BenDrain | CC0-1.0 | Footstep | 2026-12-23 |
| footstep_3 | [Footsteps_Gravel_Single_03](https://freesound.org/s/488071/) | BenDrain | CC0-1.0 | Footstep | 2026-12-23 |
| scan | [Retail Scanner (1), one beep](https://freesound.org/s/529825/) | Beetlemuse | CC0-1.0 | Scanner | 2026-12-23 |
| collect | [smallgrab2](https://freesound.org/s/702317/) | MMMaellon | CC0-1.0 | Picking something up | 2026-12-23 |
| touchdown | [big thud.wav](https://freesound.org/s/332661/) | Reitanna | CC0-1.0 | Ship touching down | 2026-12-26 |
| crash | [Metal Boom](https://freesound.org/s/209772/) | Johnnyfarmer | CC0-1.0 | Hard impact on the ship | 2026-12-26 |
| gear | [JCB_Hydraulic_Power_Steering.wav](https://freesound.org/s/340686/) | mickyman5000 | CC0-1.0 | Landing gear | 2026-12-26 |
| bike_motor | [Rotor done](https://freesound.org/s/332438/) | cabled_mess | CC0-1.0 | Hover bike motor | 2026-12-26 |
| birds | [Forest Birds singing](https://freesound.org/s/427085/) | Maxyspb | CC0-1.0 | Birds by day | 2026-12-26 |
| insects | [crickets](https://freesound.org/s/129678/) | FreethinkerAnon | CC0-1.0 | Crickets by night | 2026-12-26 |
| desert_wind | [Wind_Arctic_Storm_Breeze-001.wav](https://freesound.org/s/407013/) | erothebest | CC0-1.0 | Wind of the desert planet | 2026-12-26 |
| warden_alert | [Warning Beep](https://freesound.org/s/882941/) | Qvantor | CC0-1.0 | A Warden has seen you | 2026-12-26 |
| radio | [Walkie Talkie - Roger Beep](https://freesound.org/s/321906/) | bruce965 | CC0-1.0 | A radio call comes in | 2026-12-26 |
| music_space | [Claimed by the Void](https://opengameart.org/content/claimed-by-the-void) | LonesomeDucky | CC0-1.0 | Music: title screen and space | 2026-12-27 |
| music_calm | [Spacelife #14](https://opengameart.org/content/spacelife-14) | Delirius | CC0-1.0 | Music: on a world | 2026-12-27 |
| music_tension | [Space Graveyard - Ambient Track](https://opengameart.org/content/space-graveyard-ambient-track) | MegaJackie | CC0-1.0 | Music: while the Wardens are after the player | 2026-12-27 |
| menu_move | [Click_02_single_2015-06-21.wav](https://freesound.org/s/330075/) | PaulMorek | CC0-1.0 | Moving through a menu | 2026-12-27 |
| menu_select | [Flat Button Clicks](https://freesound.org/s/202909/) | Phil25 | CC0-1.0 | Choosing in a menu | 2026-12-27 |
| elk_1 | [elk.3.wav](https://freesound.org/s/263487/) | lwdickens | CC0-1.0 | A grazing herd calling | 2026-12-27 |
| elk_2 | [elk.2.wav](https://freesound.org/s/263488/) | lwdickens | CC0-1.0 | A grazing herd calling | 2026-12-27 |
| growl | [Beast Roar from raw to finish.wav](https://freesound.org/s/326743/) | cylon8472 | CC0-1.0 | A night hunter closing in | 2026-12-27 |
| suit | [Mask Breathing Sound ](https://freesound.org/s/256519/) | Kodack | CC0-1.0 | Breathing in the suit, where there is no air | 2026-12-26 |
| outpost | [Compressors #2.ogg](https://freesound.org/s/253628/) | KingBowser | CC0-1.0 | Machinery running at an outpost | 2026-12-26 |
| station | [Fan_Ventilation_Mono 4.wav](https://freesound.org/s/241701/) | addiofbaddi | CC0-1.0 | Hum near the station | 2026-12-26 |
| signal | [Computer Beeps and Signals](https://freesound.org/s/351257/) | Kinoton | CC0-1.0 | Signal chirps near the station | 2026-12-26 |
| flyby | [Jet Plane 6 (cleanest recording)](https://freesound.org/s/251962/) | cliftonmcarlson | CC0-1.0 | A craft going over | 2026-12-26 |
<!-- END GENERATED SOUND TABLE -->

## Animals

The grazing herds are drawn with two rigged models from OpenGameArt, both released as CC0-1.0, with their own textures.
`tools/assets/convert_creatures.py` turned the `.blend` files into the posed meshes and PNGs in `assets/creatures/`
(looked at 2026-12-26).

| Asset | Source | License | Files used |
| --- | --- | --- | --- |
| doe | [Deer Female](https://opengameart.org/content/deer-female) | CC0-1.0 | `doe.blend` |
| stag | [Old Deer Male](https://opengameart.org/content/old-deer-male) | CC0-1.0 | `deer1.blend` |
