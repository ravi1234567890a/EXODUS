# Integration tracker

Updated 2026-12-22. The lead (Agent 1) maintains this file.

| Team | Task | Owns | Needs | Builds against | Tests | Status |
|---|---|---|---|---|---|---|
| 1 Core and lead | Foundation, coordinates, shared interfaces, integration | `engine/{core,jobs,ecs,world,assets,platform,app,landscape}`, `cmake/`, root documents | | | `tests/unit/{core,jobs,ecs,world}_test.cpp`, `tests/engine/` | Foundation merged; `engine/landscape` in review |
| 2 Planet generation | 3D noise, fractals, climate, biomes, demonstration planet, matching shader noise | `engine/noise`, `engine/planet`, `shaders/noise*` | 1 | `core/random.h`, `world/planet.h` | `tests/unit/{noise,planet}_*.cpp` | First version done; see its documents for limits |
| 3 Terrain and LOD | Quadtree, neighbours, screen-space error, crack prevention, patch meshes and normals | `engine/terrain` | 1; 2 for the real surface | `world/patch.h`, `world/planet.h` | `tests/unit/terrain_*.cpp` | First version done; see its documents for limits |
| 4 Streaming | Priorities, versions, cancellation, memory budget, retirement | `engine/streaming` | 1; 3 for patch selection | `world/patch.h`, `jobs/jobs.h` | `tests/unit/streaming_*.cpp` | First version done; see its documents for limits |
| 5 Rendering and materials | Terrain drawing and materials, texture streaming to the GPU, shadows, atmosphere | `engine/gpu`, `engine/render`, `shaders/` except noise | 1 | `render/render_graph.h`, `render/renderer.h`, `assets/` | `tests/engine/`, image comparisons | In progress |
| 6 Assets | Sourced textures, checks, conversion to compressed KTX2 | `assets/external`, `assets/materials`, `engine/assets/ktx2.*`, `tools/assets`, `ASSET_LICENSES.md` | | `assets/texture_data.h`, `assets/material_def.h` | `tools/assets/test_*.py` | First version done; see its documents for limits |
| 7 Testing and performance | Independent tests, benchmarks, image comparison, CI | `tests/integration`, `tests/benchmark`, `PERFORMANCE.md`, `TESTING.md` | 1 | Every public header, `--benchmark` | Their own | In progress |
| Spaceflight | Flight model, gravity, entry, landing | `engine/physics`, `game/flight` | Checkpoint A | `world/frames.h`, `world/planet.h` | | Not started |
| Gameplay | On foot, scanning, inventory, saves | `game/` | Checkpoint B, Spaceflight | `ecs/registry.h` | | Not started |
| Ecosystems | Vegetation, creatures | `engine/ecosystem` | Checkpoint B | `world/planet.h`, `streaming/` | | Not started |
| Universe | Star systems, orbits | `engine/universe` | Vertical slice | `core/random.h`, `world/frames.h` | | Not started |

Checkpoints are defined in the [port plan](architecture/EXODUS_PORT_PLAN.md).

## Blockers

- Speed can't be measured until the program runs on Ravi's laptop.
