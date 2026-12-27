# exodus_tests: CPU only, builds without the renderer.  cmake --build <dir> --target exodus_tests
file(GLOB unit CONFIGURE_DEPENDS unit/*.cpp)
add_executable(exodus_tests main.cpp ${unit})
target_link_libraries(exodus_tests PRIVATE exo_ecs exo_world exo_assets exo_jobs exo_gameplay exo_soundscape exo_place)
target_compile_definitions(exodus_tests PRIVATE EXO_GAME_DATA_DIR="${CMAKE_SOURCE_DIR}/game/data")
foreach(module noise planet terrain streaming physics flight landscape scatter ecosystem universe)
    if(TARGET exo_${module})
        target_link_libraries(exodus_tests PRIVATE exo_${module})
    endif()
endforeach()
# One CTest entry per source file, so that `ctest --parallel` spreads them over the cores.
foreach(file ${unit})
    get_filename_component(name ${file} NAME_WE)
    string(REGEX REPLACE "_test$" "" short ${name})
    add_test(NAME unit_${short} COMMAND exodus_tests --source-file=*${name}.cpp)
endforeach()

# exodus_engine_tests: input, cameras, meshes and the render graph's planning. No GPU needed.
file(GLOB engine CONFIGURE_DEPENDS engine/*.cpp)
add_executable(exodus_engine_tests main.cpp ${engine})
target_link_libraries(exodus_engine_tests PRIVATE exo_app)
add_dependencies(exodus_engine_tests shaders)
add_test(NAME engine COMMAND exodus_engine_tests)

# Runs the real application without a window. Needs any Vulkan 1.3 driver; a software one is enough for correctness.
option(EXODUS_GPU_TESTS "Run tests that need a Vulkan driver" ON)
if(EXODUS_GPU_TESTS)
    add_test(NAME render_smoke COMMAND exodus --headless --size 640x400 --frames 8 --fixed-delta 0.016
             --validation --scene materials --screenshot ${CMAKE_BINARY_DIR}/captures/smoke.png
             --benchmark ${CMAKE_BINARY_DIR}/captures/smoke.csv)
    set_tests_properties(render_smoke PROPERTIES TIMEOUT 120 FIXTURES_SETUP smoke_picture)
    # Compute shaders checked against CPU code. Put test shaders in shaders/tests/ and use compute_fixture.h.
    file(GLOB gpu CONFIGURE_DEPENDS gpu/*.cpp gpu/*.h)
    add_executable(exodus_gpu_tests main.cpp ${gpu})
    target_link_libraries(exodus_gpu_tests PRIVATE exo_render)
    foreach(module noise planet terrain streaming landscape)
        if(TARGET exo_${module})
            target_link_libraries(exodus_gpu_tests PRIVATE exo_${module})
        endif()
    endforeach()
    add_dependencies(exodus_gpu_tests shaders)
    add_test(NAME gpu_compute COMMAND exodus_gpu_tests)

    # The game itself: the planet streams in while it renders, under validation. Instrumented builds mesh terrain so
    # slowly that the first patches arrive only after some hundred frames.
    set(planet_frames 90)
    set(planet_timeout 600)
    if(EXODUS_SANITIZER)
        set(planet_frames 600)
        # Instrumented and beside other tests, a hosted runner has needed more than 600 s.
        set(planet_timeout 1200)
    endif()
    add_test(NAME planet_smoke COMMAND exodus --headless --size 320x200 --frames ${planet_frames} --fixed-delta 0.016
             --validation --screenshot ${CMAKE_BINARY_DIR}/captures/planet.png)
    set_tests_properties(planet_smoke PROPERTIES TIMEOUT ${planet_timeout} FAIL_REGULAR_EXPRESSION "the planet drew no patches")
    set(gpu_tests render_smoke gpu_compute planet_smoke)
    # The same with a real window, swapchain and debug UI, on a virtual display.
    find_program(XVFB_RUN xvfb-run)
    if(XVFB_RUN)
        add_test(NAME window_smoke COMMAND ${XVFB_RUN} -a -s "-screen 0 1280x800x24" $<TARGET_FILE:exodus>
                 --size 1280x800 --frames 20 --no-vsync --validation
                 --screenshot ${CMAKE_BINARY_DIR}/captures/window.png)
        set(window_timeout 120)
        if(EXODUS_SANITIZER)
            # Instrumented, it has needed 95 s on a hosted runner, and more than 120 s with the richer starting area.
            set(window_timeout 600)
        endif()
        set_tests_properties(window_smoke PROPERTIES TIMEOUT ${window_timeout} RESOURCE_LOCK display)
        list(APPEND gpu_tests window_smoke)
    endif()
    if(EXODUS_SANITIZER)
        # Mesa's driver keeps 112 bytes in globals that look leaked once the driver is unloaded. The CPU tests
        # still check for leaks.
        set_tests_properties(${gpu_tests} PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
    endif()
endif()

add_subdirectory(integration)
add_subdirectory(benchmark)
