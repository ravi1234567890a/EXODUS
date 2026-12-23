# Testing

```
ctest --test-dir build/linux-release --output-on-failure              # Linux
ctest --test-dir build/windows -C Release --output-on-failure         # Windows
```

| Test | Covers | Needs |
|---|---|---|
| `unit_*`, one per file in `tests/unit` | Seeds (pinned values), random streams, reference frames, cube-sphere edges, patches, jobs, asset cache, config, files, ECS | Nothing |
| `engine` | Render graph planning, camera and frustum, mesh packing, input, command line | Nothing |
| `gpu_compute` | Compute shaders against CPU results, through `tests/gpu/compute_fixture.h` | A Vulkan 1.3 driver |
| `render_smoke` | The real program without a window: 8 frames, screenshot, benchmark file | A Vulkan 1.3 driver |
| `window_smoke` | The real program with a window, swapchain and debug overlay | Linux with `xvfb-run` |
| `render_reference` | The picture from `render_smoke` against `tests/integration/references/` | `render_smoke` |
| `image_compare` | The comparison itself: accepts dithering, notices small objects and slight shifts | Nothing |
| `window_scenarios` | Resizing, minimising, full screen, vsync, and shader reload with changed, damaged and missing files | A driver; on Linux `xvfb-run`, and `openbox` for minimising and full screen |
| `planet_streaming` | The real planet, mesher, level selection and scheduler on real threads: a descent from orbit without holes or cracks and within the memory budget; the same bits for any number of workers | Nothing |
| `planet_smoke` | The game itself: the planet streams in while it renders, and is drawn | A Vulkan 1.3 driver |
| `planet_descent` | The game's planet view flown from 400 km to the ground and back twice: no holes (rare one-pixel pinholes while moving are allowed), a still picture when standing, no more memory the second time | A Vulkan 1.3 driver. About two minutes. Not run on Windows or under the sanitizers |
| `game_loop` | The first loop played with keys and mouse through the game's own classes: take off, land, leave the ship, scan and collect, repair, take off, save and load. The scene is drawn only for a few pictures | A Vulkan 1.3 driver |
| `laptop_test` | That the test program for the target laptop works, not how fast anything is | A driver and a window |

The driver tests, except `laptop_test`, run under Vulkan validation, including synchronisation validation, and fail on any validation error.

## Reference pictures

A test fails if more than 0.05% of the pixels differ visibly, if more than 10% of any 16x16 tile does, or if the lit pixels shift by more than 0.4 of 255 on average. That is enough to notice 2% more exposure, or reflectance at normal incidence rising from 0.04 to 0.05. On failure, `captures/smoke-difference.png` shows where, in red.

If a change of the picture is intended, look at the new one, copy `build/linux-release/captures/smoke.png` over the reference, and say in the pull request why it changed. References come from Mesa's CPU driver and are not meant for other drivers.

## Before a merge

CI builds with Visual Studio on Windows and GCC on Linux, and runs the tests in each. `linux-asan` checks memory use and undefined behaviour. Run `linux-tsan` for code that uses threads: `build/linux-tsan/bin/exodus_tests`.

## What this does not show

- CI and the cloud machines have **no GPU**. Rendering there runs on Mesa's CPU driver. It shows that our Vulkan use is valid and the picture is right. It says nothing about speed, and nothing about NVIDIA's driver.
- Gamepads have not been tested.
- The window tests judge the image the renderer produced, not what the display finally showed.
