# Testing

```
ctest --test-dir build/linux-release --output-on-failure              # Linux
ctest --test-dir build/windows -C Release --output-on-failure         # Windows
```

| Test | Covers | Needs |
|---|---|---|
| `unit` | Seeds (pinned values), random streams, reference frames, cube-sphere edges, patches, jobs, asset cache, config, files, ECS | Nothing |
| `engine` | Render graph planning, camera and frustum, mesh packing, input, command line | Nothing |
| `gpu_compute` | Compute shaders against CPU results, through `tests/gpu/compute_fixture.h` | A Vulkan 1.3 driver |
| `render_smoke` | The real program without a window: 8 frames, screenshot, benchmark file | A Vulkan 1.3 driver |
| `window_smoke` | The real program with a window, swapchain and debug overlay | Linux with `xvfb-run` |

The three driver tests run under Vulkan validation, including synchronisation validation, and fail on any validation error.

## Before a merge

CI builds with Visual Studio on Windows and GCC on Linux, and runs the tests in each. `linux-asan` checks memory use and undefined behaviour. Run `linux-tsan` for code that uses threads: `build/linux-tsan/bin/exodus_tests`.

## What this does not show

- CI and the cloud machines have **no GPU**. Rendering there runs on Mesa's CPU driver. It shows that our Vulkan use is valid and the picture is right. It says nothing about speed, and nothing about NVIDIA's driver.
- The smoke tests do not compare the picture with a reference yet.
- Resizing, minimising, full screen, gamepads and shader reload have been written but not tested by hand.
