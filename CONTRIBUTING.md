# Working on EXODUS

## Build and test

```
# Windows: Visual Studio 2022 with the C++ workload, CMake 3.25+, and the Vulkan SDK
cmake --preset windows
cmake --build --preset windows-release
ctest --test-dir build/windows -C Release --output-on-failure

# Linux: GCC 13+ or Clang 17+, Ninja, glslang-tools, X11 development headers
cmake --preset linux-release
cmake --build --preset linux-release
ctest --test-dir build/linux-release --output-on-failure
```

CPU-only work needs neither a GPU nor a shader compiler run: `cmake --build build/linux-release --target exodus_tests`.
Before merging, tests must also pass with `linux-asan`, and with `linux-tsan` for anything that uses threads.

## Keep the README current

Every finished piece of work updates [README.md](README.md) before it counts as done, however small the change: what
works, what does not, the controls, and the pictures if the game looks different. Pictures come only from real runs of
the game, with their commands in [docs/images/README.md](docs/images/README.md).

## Conventions

- C++20, namespace `exo`. A team module uses a nested namespace: `exo::terrain`, `exo::streaming`.
- Types `PascalCase`, functions and variables `camelCase`, private members `m_name`, constants `kName`, macros `EXO_`.
  Files are `snake_case`. 4 spaces, 120 columns; `.clang-format` settles the rest.
- Include paths start at `engine/`: `#include "world/patch.h"`.
- Units are SI: metres, seconds, radians, kelvin, candela per square metre. State the unit wherever it isn't one of these.
- Right-handed axes. A planet's rotation axis is +Y. A camera or craft looks along its local -Z with +Y up.
- World positions are doubles in a named reference frame. Floats are for offsets from a nearby double origin.
- Expected failures return `Result<T>` or `Status`. Broken assumptions stop at `EXO_ASSERT`, in every build type.
- Our code compiles without warnings; warnings are errors.
- Comments explain why, not what.

## Determinism

Saves store only what the player changed, so the generated world must be the same on every machine and compiler.

- Get randomness from `Seed::child("name", index)` and `Random` (`core/random.h`). Never add numbers to a seed.
- In generation code use integers and `+ - * / sqrt` on doubles. `std::sin`, `exp` and `pow` differ between C runtimes.
- The build turns floating-point contraction off. Never enable fast-math.
- A result must depend only on its inputs, never on the order in which jobs finish.

## Branches and reviews

`main` always builds and passes its tests. Work on a branch and open a pull request against `main`.
Change only directories you own (see `docs/TRACKER.md`). To change a shared header, agree it with its owner first.
Never commit downloaded textures: `assets/external/` holds the manifest and `ASSET_LICENSES.md` the licenses.
