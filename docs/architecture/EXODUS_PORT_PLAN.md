# EXODUS port plan

## Starting point

On 2026-12-22 the EXODUS repository held no engine: no commits at all when work began, and Ravi confirmed that no other C++ codebase exists. The engine described here was written from nothing under the first directive. There was no baseline build and no existing functionality to preserve.

"Port" therefore means bringing ideas from `simple-drive-`, a browser hover-speeder game, into a new native engine. No JavaScript, Three.js or shader code is copied. The findings are in the [audit](../audit/simple-drive-audit.md).

## Current architecture

See [ARCHITECTURE.md](../../ARCHITECTURE.md). In short: C++20, Vulkan 1.3, a render graph, GPU culling, double-precision reference frames, a job system and deterministic seeds, all in separate libraries.

## What we take from the audit

| Audit item | Decision | Where and when |
|---|---|---|
| Seeds and hashing | Replaced by 64-bit seeds derived by name | Done, `core/random.h` |
| Flat coordinates | Rejected. Reference frames and camera-relative rendering instead | Done, `world/frames.h`, `render/` |
| 2D simplex noise that repeats every 209 units | Rejected. Hash-based 3D noise | Agent 2, `noise/` |
| fBm, ridged fractals, rounded ridges, domain warping | Kept as mathematics | Agent 2, `noise/` |
| Five biome height recipes | Shapes kept, frequencies redesigned for a sphere | Agent 2, `planet/` |
| Fixed 256 m terrain grid | Rejected. Quadtree per cube face | Agent 3, `terrain/` |
| Scheduling: nearest first, keep old geometry, separate scenery layers | Policy kept, code rewritten on worker threads | Agent 4, `streaming/` |
| Slope and height material blending | Idea kept, with full PBR materials | Agent 5, `render/` |
| 1K albedo textures | Rejected. New scanned sets | Agent 6 |
| Three.js renderer, sky, water, haze, browser input and loading | Rejected | |
| Save format with checksum and backup | Kept for later | Phase 9 of the roadmap |
| Hover vehicle | Later, for ground vehicles only, with a push-only spring and fixed step | After the vertical slice |
| Grass on a scrolling grid, baked crowds, herds, camera smoothing, audio layering | Later | After terrain streaming works |
| Roads, autopilot, traffic, city | Not planned | |

## Sequence and dependencies

```
seeds, frames, patch types, jobs (done)
   |-- noise --> planet surface --.
   |-- quadtree, patch meshes -----+--> terrain on screen --> materials --> validation
   |-- streaming scheduler -------'          ^
   '-- renderer foundation (done) -----------'
```

1. Agents 2, 3 and 4 work in parallel against `world/planet.h` and `world/patch.h`, each with its own stand-in for the others.
2. **Checkpoint A:** patches of a real `PlanetSurface` are built through the scheduler, on the CPU, with seam and determinism tests.
3. **Checkpoint B:** those patches are drawn, from orbit to the ground, with a free camera.
4. **Checkpoint C:** sourced PBR materials blend across the terrain.
5. **Checkpoint D:** measured on Ravi's laptop, then tuned.

Agent 7 tests each checkpoint before it is called done.

## Rules for shared code

- `core`, `jobs`, `ecs`, `world` and `assets` belong to the lead. Others ask for changes; they don't edit.
- A public header changes only after everyone who uses it has been told.
- Every merge to `main` builds on Windows and Linux with all tests passing.

## Targets

| Area | Target | How it is checked |
|---|---|---|
| Determinism | Identical bits from MSVC, GCC and Clang | Pinned values, run on both systems |
| Seams | Shared vertices bit-identical across faces and levels | Exhaustive edge tests |
| Precision | Under 1 mm error at the surface and 1 AU from the star | Unit tests |
| Frame rate | 60 fps at 2560x1600 on the RTX 5060 Laptop | Benchmark on Ravi's laptop |
| Streaming | No visible holes, and no frame over 33 ms caused by loading | Flight benchmark, orbit to ground |
| GPU memory | Under 7 GB of the 8 GB | Overlay and benchmark |

The last three are goals. Nothing has been measured on the target hardware yet.
