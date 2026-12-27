# Architecture

## Modules

Each module is a static library in `engine/<name>`, linked only to what it may use. An include that breaks the layering fails to compile or link.

```
game            the EXODUS executable
  app           start-up, main loop, debug overlay
    render      render graph, renderer, meshes, materials, camera
      gpu       Vulkan device, memory, pipelines, frames, presentation
        platform  window, input, image files
      assets    asset cache, texture and material definitions
    ecs         entities and components
  streaming     schedules patch generation            (Agent 4)
  terrain       quadtree, LOD, patch meshes           (Agent 3)
  planet        fields, biomes, PlanetSurface         (Agent 2)
  noise         3D noise and fractals                 (Agent 2)
    jobs        worker threads
    world       reference frames, planet and patch types
      core      log, config, files, memory, random numbers, profiler
```

`core`, `jobs`, `ecs`, `world`, `assets` and the team modules never include window or GPU headers. They build and are tested without either.

## Technology choices

| Choice | Alternatives | Why |
|---|---|---|
| **Vulkan 1.3** | Direct3D 12 | See below |
| **C++20** | C++23 | Everything we need, in all three compilers we build with |
| **SDL3** for window and input | GLFW, raw Win32 | Gamepads, high-DPI and raw mouse input come included |
| **GLSL** through glslang | HLSL (DXC), Slang | Direct access to every Vulkan feature we use, and the compiler is available on each build machine. Slang's modules are attractive if the shader code grows large; it also produces SPIR-V, so shaders could move one at a time |
| **CMake** presets | Premake, Bazel | Visual Studio opens it directly, and all our dependencies support it |
| **Own ECS**, sparse sets | EnTT, archetypes | About 150 lines cover our needs. Vegetation and terrain are not entities, so raw iteration speed over millions is not required |
| **Own job system** | oneTBB, enkiTS | We need the rule that streaming can never occupy every worker |
| **GLM** for maths | Own library | Commodity code |
| **Jolt** for physics, when needed | PhysX, Bullet | Has a double-precision build, which planet-scale positions need. Not added yet; Spaceflight confirms the choice |
| **miniaudio** for audio, when needed | SDL audio, FMOD | Free and small, with spatial mixing. Not added yet |

### Vulkan or Direct3D 12

Both reach every feature of the RTX 5060: ray tracing, mesh shaders, bindless resources. Two things decided it.

- **Verification.** Our automated and cloud machines have no GPU. Mesa's lavapipe runs Vulkan 1.3 on the CPU, including ray queries and mesh shaders, so every change can run the real renderer under the validation layers. The Direct3D equivalent, WARP, runs only on Windows.
- **Upscalers.** Checked on 2026-12-22:

| Technology | Vulkan |
|---|---|
| DLSS Super Resolution | NVIDIA supplies a Vulkan interface |
| DLSS Frame Generation | **Unconfirmed.** NVIDIA's [Streamline page](https://developer.nvidia.com/rtx/streamline/get-started) lists only Direct3D as the engine requirement, while its sample code checks for Vulkan |
| FSR upscaling and frame generation | Yes, [since FSR SDK 2.4](https://www.gamingonlinux.com/2026/10/amd-fsr-sdk-2-4-is-out-with-fsr-upscaling-4-1-2-for-older-hardware-and-vulkan-support/) |
| XeSS Super Resolution | To confirm when we integrate it |
| XeSS Frame Generation | **No.** [Intel's guide](https://raw.githubusercontent.com/intel/xess/main/doc/xess_fg_developer_guide_english.md) requires Direct3D 12 |

The cost of Vulkan is therefore XeSS Frame Generation, and possibly DLSS Frame Generation. FSR frame generation is the fallback. If DLSS Frame Generation turns out to be essential and unavailable, the options are presenting through a Direct3D swapchain that shares images with Vulkan, or a second backend behind `gpu/`.

## Rendering

**Bindless.** One descriptor set holds every texture and sampler. Buffers are reached through 64-bit addresses in push constants. No pass builds descriptor sets, and any shader can reach any material, which GPU-driven rendering and ray tracing both need.

**Render graph** (`render/render_graph.h`). Each frame, passes declare what they read and write. The graph drops passes nobody uses, inserts every barrier, and supplies temporary textures. Its planning step is plain CPU code with unit tests. New effects are passes added through `Renderer::addSceneHook`.

**GPU-driven geometry.** All meshes share one vertex and one index buffer. A compute shader tests every instance against the view and writes the draw list; the CPU issues one draw. Occlusion culling and meshlets extend this path.

**Current frame:** cull, opaque (PBR, direct sun, uniform ambient), debug lines, tone mapping, overlay, present.

**Lighting units** are physical: lux and candela per square metre, with exposure in EV100. **Depth** is a 32-bit float, reversed, with the far plane at infinity, so a cockpit and a planet share one depth buffer.

**Planned frame:** cull (two-phase occlusion), depth and motion, sun shadows, G-buffer or visibility buffer, GTAO, ray-traced or screen-space reflections, lighting, atmosphere and clouds, water, particles, temporal upscaling, bloom, tone mapping. None of these exist yet. `gpu::DeviceCaps` reports what the hardware offers, so each can choose a method and a fallback.

## World coordinates

- A position is a **reference frame plus a double-precision offset in metres** (`world/frames.h`). Frames form a tree: star system, planet, rotating planet surface, spacecraft. Conversions carry velocity correctly between rotating frames.
- A double resolves about 0.03 mm at 1 AU and 1 nm at Earth's radius.
- The renderer subtracts the camera position in doubles and sends **camera-relative floats** to the GPU. This happens in one place, `Renderer::render`. The test scene sits 1 AU from its origin to keep it honest.
- **Planet surfaces** use six cube faces with a quadratic projection (`world/patch.h`). It uses only algebra and square roots, so it gives the same bits on every compiler. Points on shared edges and between levels are bit-identical, so patches start from exactly the same vertices.

## Determinism

The generated world must be the same on every machine, because saves store only changes. `core/random.h` supplies 64-bit seeds whose children are derived by name and index, and independent random streams. The rules are in [CONTRIBUTING.md](CONTRIBUTING.md#determinism). Tests pin known values.

## Frame and threads

The main thread runs input, simulation at a fixed 60 Hz, scene building and command recording. Two frames can be in flight. Workers run jobs in three priorities, and at least a quarter of them (minimum one) stay free of streaming work. Only the main thread touches the GPU device; jobs hand results back to it.

## Errors

Expected failures return `Result<T>` with a message. Broken assumptions stop the program at `EXO_ASSERT` in every build, after writing the log; Windows crashes also write a minidump. Logs, crash dumps and settings are in `%LOCALAPPDATA%\Exodus`.
