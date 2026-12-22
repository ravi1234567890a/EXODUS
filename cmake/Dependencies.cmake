# Small libraries are vendored in third_party/. SDL3 is large, so it is downloaded once,
# pinned by hash. Versions and licences: third_party/README.md.
include(FetchContent)
find_package(Threads REQUIRED)

set(TP ${CMAKE_SOURCE_DIR}/third_party)

# --- SDL3: window, input, gamepad ---
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
set(SDL_AUDIO OFF CACHE BOOL "" FORCE)
set(SDL_RENDER OFF CACHE BOOL "" FORCE)
set(SDL_GPU OFF CACHE BOOL "" FORCE)
set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
# This archive carries the unmodified SDL 3.4.22 source tree in SDL/.
FetchContent_Declare(sdl3
    URL https://static.crates.io/crates/sdl3-src/sdl3-src-3.4.22.crate
    URL_HASH SHA256=2cbd7913d7516da9b6b06701ef3b0b6f0aaba998d3ab8845c87cddd649ba30bd
    DOWNLOAD_NAME sdl3-src-3.4.22.tar.gz
    SOURCE_SUBDIR SDL
    EXCLUDE_FROM_ALL SYSTEM)
FetchContent_MakeAvailable(sdl3)

# --- Header-only ---
add_library(tp_headers INTERFACE)
target_include_directories(tp_headers SYSTEM INTERFACE
    ${TP}/vulkan-headers ${TP}/volk ${TP}/vma ${TP}/glm ${TP}/doctest)
target_compile_definitions(tp_headers INTERFACE
    VK_NO_PROTOTYPES
    GLM_FORCE_DEPTH_ZERO_TO_ONE GLM_FORCE_RADIANS GLM_FORCE_EXPLICIT_CTOR
    GLM_FORCE_XYZW_ONLY GLM_ENABLE_EXPERIMENTAL)

# --- Compiled: volk (Vulkan loader), VMA (GPU memory), Dear ImGui (debug UI) ---
add_library(tp_graphics STATIC
    ${TP}/volk/volk.c
    ${TP}/vma_impl.cpp
    ${TP}/imgui/imgui.cpp ${TP}/imgui/imgui_draw.cpp
    ${TP}/imgui/imgui_tables.cpp ${TP}/imgui/imgui_widgets.cpp
    ${TP}/imgui/backends/imgui_impl_sdl3.cpp ${TP}/imgui/backends/imgui_impl_vulkan.cpp)
target_include_directories(tp_graphics SYSTEM PUBLIC ${TP}/imgui ${TP}/imgui/backends)
target_compile_definitions(tp_graphics PUBLIC IMGUI_IMPL_VULKAN_USE_VOLK IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
target_link_libraries(tp_graphics PUBLIC tp_headers SDL3::SDL3-static PRIVATE ${CMAKE_DL_LIBS})
if(MSVC)
    target_compile_options(tp_graphics PRIVATE /W0)
else()
    target_compile_options(tp_graphics PRIVATE -w)
endif()
