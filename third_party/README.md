# Third-party libraries

All are free for commercial use. None is a game engine.

| Library | Version | License | Used for | Where it came from |
|---|---|---|---|---|
| SDL3 | 3.4.22 | Zlib | Window, keyboard, mouse, gamepad, PNG writing | Downloaded at configure time, pinned by SHA-256 in `cmake/Dependencies.cmake` |
| Vulkan-Headers | 1.3.275 | Apache-2.0 | Vulkan API | Ubuntu 24.04 `libvulkan-dev` |
| volk | 1.3.275 | MIT | Loads Vulkan functions | Ubuntu 24.04 `libvulkan-volk-dev` |
| Vulkan Memory Allocator | 3.3.0 | MIT | Suballocates GPU memory | `vk-mem` 0.5.0 on crates.io, which carries the original header |
| Dear ImGui | 1.93.1 | MIT | Debug overlay only | `dear-imgui-sys` 0.24.0 on crates.io, which carries the original source |
| GLM | 0.9.9.8 | MIT | Vector and quaternion maths | Ubuntu 24.04 `libglm-dev` |
| doctest | 2.4.11 | MIT | Tests | Ubuntu 24.04 `doctest-dev` |

Build tools, not shipped: glslang (from the Vulkan SDK) and CMake.

Do not edit these files. `vma_impl.cpp` is ours; it compiles the Vulkan Memory Allocator.
