# Performance

**Goal:** 60 fps (16.7 ms) at 2560x1600 on a Core Ultra 9 275HX with an RTX 5060 Laptop GPU (8 GB).

## Measurements

None yet. The engine has only run on a CPU-based Vulkan driver, whose timings mean nothing for a graphics card. The program labels such runs in its overlay, log and benchmark files. Do not copy them here.

## How to measure

```
Exodus.exe --size 2560x1600 --frames 2000 --no-vsync --benchmark result.csv
```

The file starts with the GPU, driver and summary (average, median, 99th percentile, 1% low), followed by the CPU frame time and GPU time of each frame. The 1% low is the average rate over the slowest 1% of frames. Close other programs, plug the laptop in, and discard the first run, which compiles shaders into the driver's cache.

The overlay (F1) shows each GPU pass, main-thread zones, worker time, graphics memory against the driver's budget, and system memory by subsystem.

## Known costs to revisit

- The finished image is copied to the window with a blit. Writing to the window's image directly saves that copy.
- Temporary textures are reused between frames but don't share memory within one.
- Every instance is converted and uploaded each frame. Fine for thousands; large static sets need GPU-side storage.
