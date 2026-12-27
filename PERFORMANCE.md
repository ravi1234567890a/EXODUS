# Performance

**Goal:** 60 fps (16.7 ms) at 2560x1600 on a Core Ultra 9 275HX with an RTX 5060 Laptop GPU (8 GB).

## Measurements

None yet. The engine has only run on a CPU-based Vulkan driver, whose timings mean nothing for a graphics card. The program labels such runs in its overlay, log and benchmark files. Do not copy them here.

### Terrain on the processor

`exodus_world_benchmark`, 2026-12-23, one core of a cloud Xeon at 2.1 GHz, optimised Linux build. **Not the target laptop.** Counts are the same on every machine; times are not.

| Camera height | Patches above the horizon | Patches kept | Triangles above the horizon | Memory | Work to load from nothing |
|---|---|---|---|---|---|
| 4,500 km | 16 | 30 | 0.1 million | 8 MiB | 0.4 s |
| 50 km | 591 | 1,210 | 4.8 million | 311 MiB | 18 s |
| 2 m | 1,421 | 2,502 | 11.6 million | 642 MiB | 37 s |

These are for 64 x 64 cells per patch and a view 1,600 pixels high, before frustum culling. The work is spread over the streaming workers.

### The game's main thread

2026-12-26, a 4-core cloud machine without a GPU, optimised Linux build. **Not the target laptop.** Measured by a throwaway harness on the home planet, camera 3 m above the ground: 91,653 plants and rocks in the streamed cells (20,000 kept), with stand-in shapes for their models, and a creature trail crossing the view. Three runs each.

| Per frame | Before | After |
|---|---|---|
| Choosing which plants and rocks to draw | 10.0 to 11.7 ms | 3.8 to 4.2 ms |
| Creature footprints (average over 200 frames) | 8.3 to 10.8 ms | 0.02 to 0.03 ms |
| Terrain level selection (unchanged) | 1.9 to 2.2 ms | 1.7 to 1.8 ms |

The whole game, `--headless --size 1280x720 --frames 80`, on Mesa's CPU driver (**software driver: these are not graphics card times**, and the driver competes with the game for the same cores). Averages over the last 40 frames, before the two changes above:

| | Home planet, landed | Moon, landed |
|---|---|---|
| Opaque pass | 4,865 ms | 2,143 ms |
| Sun shadows | 2,009 ms | 237 ms |
| Clouds | 779 ms | none |
| Atmosphere | 286 ms | 37 ms |
| Scenery draw list, main thread | 8.5 ms | none |
| Terrain selection, main thread | 6.8 ms | 7.6 ms |
| Creatures, main thread | 4.6 ms | 0 ms |

The order of the GPU passes is only a hint of where to look on a graphics card. The desert planet was not measured.

## How to measure

**On the target laptop, without development tools:** the CI artifact `EXODUS-Test` holds a program that runs by itself for about a minute, full screen, and leaves one zip file with a report and pictures. Its `README.txt` explains the steps. The report covers the graphics card and driver, frame times and GPU passes for five fixed scenes, memory, whether the laptop was plugged in, and the terrain costs above.

**With a build:**

```
EXODUS-Test.exe
Exodus.exe --size 2560x1600 --frames 2000 --no-vsync --benchmark result.csv
exodus_world_benchmark
```

The CSV starts with the GPU, driver and summary (average, median, 99th percentile, 1% low), then the average time of each GPU pass, main-thread zone and the workers over the second half of the run, followed by the CPU frame time and GPU time of each frame. To measure the moon, put `debug.start_on_moon = true` in `settings.ini` (`%LOCALAPPDATA%\Exodus`). The 1% low is the average rate over the slowest 1% of frames. Close other programs, plug the laptop in, and discard the first run, which compiles shaders into the driver's cache.

The overlay (F1) shows each GPU pass, main-thread zones, worker time, graphics memory against the driver's budget, and system memory by subsystem.

## Known costs to revisit

- The finished image is copied to the window with a blit. Writing to the window's image directly saves that copy.
- Temporary textures are reused between frames but don't share memory within one.
- Every instance is converted and uploaded each frame. Fine for thousands; large static sets need GPU-side storage.
