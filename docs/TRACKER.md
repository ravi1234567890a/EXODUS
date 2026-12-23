# Integration tracker

Updated 2026-12-22. The lead (Agent 1) maintains this file.

| Team | Task | Owns | Needs | Builds against | Tests | Status |
|---|---|---|---|---|---|---|
| 1 Core and lead | Foundation, coordinates, shared interfaces, integration | `engine/{core,jobs,ecs,world,assets,platform,app,landscape}`, `cmake/`, root documents | | | `tests/unit/{core,jobs,ecs,world}_test.cpp`, `tests/engine/` | Foundation merged; `engine/landscape` in review |
| 2 Planet generation | 3D noise, fractals, climate, biomes, demonstration planet, matching shader noise | `engine/noise`, `engine/planet`, `shaders/noise*` | 1 | `core/random.h`, `world/planet.h` | `tests/unit/{noise,planet}_*.cpp` | First version done; see its documents for limits |
| 3 Terrain and LOD | Quadtree, neighbours, screen-space error, crack prevention, patch meshes and normals | `engine/terrain` | 1; 2 for the real surface | `world/patch.h`, `world/planet.h` | `tests/unit/terrain_*.cpp` | First version done; see its documents for limits |
| 4 Streaming | Priorities, versions, cancellation, memory budget, retirement | `engine/streaming`, `engine/scatter`, `assets/scatter` | 1; 3 for patch selection | `world/patch.h`, `jobs/jobs.h` | `tests/unit/streaming_*.cpp` | First version done; see its documents for limits |
| 5 Rendering and materials | Terrain drawing and materials, texture streaming to the GPU, shadows, atmosphere | `engine/gpu`, `engine/render`, `shaders/` except noise | 1 | `render/render_graph.h`, `render/renderer.h`, `assets/` | `tests/engine/`, image comparisons | In progress |
| 6 Assets | Sourced textures, checks, conversion to compressed KTX2 | `assets/external`, `assets/materials`, `engine/assets/{ktx2,model}.*`, `assets/models`, `tools/assets`, `ASSET_LICENSES.md` | | `assets/texture_data.h`, `assets/material_def.h` | `tools/assets/test_*.py`, `tests/unit/{ktx2,model}_test.cpp` | First version done; see its documents for limits |
| 7 Testing and performance | Independent tests, benchmarks, image comparison, CI | `tests/integration`, `tests/benchmark`, `PERFORMANCE.md`, `TESTING.md` | 1 | Every public header, `--benchmark` | Their own | In progress |
| Spaceflight | Flight model, gravity, atmosphere, landing | `engine/physics`, `game/flight` | Checkpoint B for play | `world/frames.h`, `world/planet.h` | `tests/unit/flight_*.cpp` | Started (parts that need no drawn planet) |
| Gameplay | Scanning, inventory, factions, missions, saves | `game/gameplay`, `game/data` | Checkpoint B for play | `ecs/registry.h`, `platform/input.h` | `tests/unit/gameplay_*.cpp` | Started (rules without drawing) |
| Ecosystems | Creatures and living behaviour | `engine/ecosystem` | `engine/scatter` | `world/planet.h`, `streaming/` | | Not started |
| Universe | Star systems, orbits | `engine/universe` | Vertical slice | `core/random.h`, `world/frames.h` | | Not started |

Ecosystems waits for scatter; Universe waits for the first playable planet.

Checkpoints are defined in the [port plan](architecture/EXODUS_PORT_PLAN.md).

## Next tasks

In order. The lead gives each team its next one when it finishes. A pull request merges once another agent has
reviewed it, it is up to date with `main`, and Linux and Windows pass.

| Team | Now | Then |
|---|---|---|
| Lead | Terrain in the game (checkpoint B); saves that survive a power cut | Frame pacing and memory budgets with the whole planet running |
| 2 Planet | Rivers, lakes, eroded valleys (`SurfaceSample::waterElevation`) | Shader versions of ridges and warps |
| 3 Terrain | Batched sampling; 40-byte packed vertices | Smaller resident set at eye height |
| 4 Streaming and scatter | `engine/scatter`: rocks and plants in three ranges | Saving what was collected |
| 5 Rendering | Terrain and material drawing, then atmosphere and sky | Water, drawing scatter instances |
| 6 Assets | Free, licensed 3D models and a mesh loader | Audio sources |
| 7 Testing | Picture, window and streaming tests; laptop test program | Test checkpoint B; benchmarks per merge |
| Spaceflight | Physics and flight rules with tests | Ship mode in the game, after the terrain is drawn |
| Gameplay | Scanning, inventory, factions, missions, saves | Hook into the game, after the terrain is drawn |

## Blockers

- Speed can't be measured until the program runs on Ravi's laptop.
