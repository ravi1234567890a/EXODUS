# Roadmap

A phase ends when its exit condition has been shown in the running program and its tests pass.

| Phase | Content | Exit condition | Status |
|---|---|---|---|
| 0 Foundation | Build system, window, input, jobs, ECS, Vulkan device, render graph, first PBR image, tests, CI | Runs and tests pass on Windows and Linux | In review |
| 1 Deterministic core | Seeds, random streams, 3D noise, reference frames, shader noise that matches the CPU | Same values from every compiler, and from CPU and GPU | Seeds and frames done; noise in progress |
| 2 Planet | Spherical terrain, continents, mountains, climate, biomes | One demonstration planet with reference tests | In progress |
| 3 Terrain streaming | Quadtree LOD, crack prevention, scheduler, cancellation | Orbit to ground without holes or cracks | In progress |
| 4 Rendering and assets | Full PBR terrain materials, texture streaming, shadows, atmosphere | The planet is lit and textured from orbit and on foot | Not started |
| 5 Validation | Benchmarks on the laptop, tuning, regression tests | 60 fps goal measured | Not started |
| 6 Spaceflight | Flight model, orbit, entry, landing, take-off | Fly down, land and return | Not started |
| 7 Vertical slice | On foot, vegetation, creatures, scanning, collecting, save and load | The whole loop, played start to finish | Not started |
| 8 Advanced graphics | GTAO, ray tracing, temporal upscaling, clouds, water | Each measured against its cost | Not started |
| 9 Universe and gameplay | Star systems, moons, inventory, crafting, bases, factions | Planned in detail after phase 7 | Not started |

## Highest risks

1. **Frame rate at 2560x1600 on 8 GB of graphics memory.** Unknown until the laptop runs it. Plan: measure at every checkpoint, render below native resolution with temporal upscaling, and keep a budget per pass.
2. **Terrain from orbit to boots without popping, holes or stutter.** This is the hardest part of the design. Plan: vertices that blend between levels, old geometry kept until the new is ready, and an automated flight test.
3. **No GPU in the development environment.** We can prove correctness, not speed or driver behaviour. Plan: regular runs on the laptop.
4. **DLSS Frame Generation on Vulkan is unconfirmed.** See ARCHITECTURE.md. Decide before phase 8.
5. **Several teams at once.** Plan: owned directories, shared headers with one owner, checkpoints.
