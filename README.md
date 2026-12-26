# EXODUS

A native Windows space exploration game on its own C++ engine: fly from space to the surface of a procedural planet, explore, scan, collect, take off again.

**Status: engine foundation.** The program opens a window and shows a material test scene with a free-flying camera. There is no planet, spacecraft or gameplay yet. [ROADMAP.md](ROADMAP.md) says what comes next.

![Material test scene, rendered by a software driver](docs/images/first-frame-software-renderer.png)

## Build and run

On Windows you need Visual Studio 2022 (C++ workload), CMake 3.25 or newer, and the [Vulkan SDK](https://vulkan.lunarg.com).

```
cmake --preset windows
cmake --build --preset windows-release
build\windows\bin\Release\Exodus.exe
```

Fly with W A S D and Q E, hold the right mouse button to look, and hold Left Shift to go faster. F1 toggles the debug overlay; F5 reloads changed shaders. `Exodus.exe --help` lists the options for captures and benchmarks.

To measure frame times, run `Exodus.exe --size 2560x1600 --frames 2000 --no-vsync --benchmark result.csv`. The file lists the average time of each graphics pass and of the main thread's main steps ([PERFORMANCE.md](PERFORMANCE.md)).

### Sound

The ship, hover bike, footsteps, scanner and wind are heard, as are the landing gear, touchdown and hard impacts. The home planet has birds by day and crickets by night, the desert planet its own wind, and space is silent. All are real recordings, credited in [ASSET_LICENSES.md](ASSET_LICENSES.md); `python tools/assets/game_assets.py` fetches them. Set `audio.volume` (0 to 1) to change the loudness.

Linux builds exist for development and automated tests; see [CONTRIBUTING.md](CONTRIBUTING.md).

## Documents

| | |
|---|---|
| [ARCHITECTURE.md](ARCHITECTURE.md) | How the engine is put together, and why |
| [docs/architecture/EXODUS_PORT_PLAN.md](docs/architecture/EXODUS_PORT_PLAN.md) | Execution plan and what is taken from the old project |
| [docs/TRACKER.md](docs/TRACKER.md) | Who owns what, dependencies and status |
| [ROADMAP.md](ROADMAP.md) | Phases and their exit conditions |
| [CONTRIBUTING.md](CONTRIBUTING.md) | Building, conventions, determinism rules |
| [TESTING.md](TESTING.md) | What is tested, and what the tests cannot show |
| [PERFORMANCE.md](PERFORMANCE.md) | Targets and how to measure |
| [KNOWN_ISSUES.md](KNOWN_ISSUES.md) | Current limitations |
| [ASSET_LICENSES.md](ASSET_LICENSES.md) | External textures and their licenses |
| [third_party/README.md](third_party/README.md) | Libraries and their licenses |
