# exodus_tests: CPU only, builds without the renderer.  cmake --build <dir> --target exodus_tests
file(GLOB unit CONFIGURE_DEPENDS unit/*.cpp)
add_executable(exodus_tests main.cpp ${unit})
target_link_libraries(exodus_tests PRIVATE exo_ecs exo_world exo_assets exo_jobs)
foreach(module noise planet terrain streaming)
    if(TARGET exo_${module})
        target_link_libraries(exodus_tests PRIVATE exo_${module})
    endif()
endforeach()
add_test(NAME unit COMMAND exodus_tests)

# exodus_engine_tests: input, cameras, meshes and the render graph's planning. No GPU needed.
file(GLOB engine CONFIGURE_DEPENDS engine/*.cpp)
add_executable(exodus_engine_tests main.cpp ${engine})
target_link_libraries(exodus_engine_tests PRIVATE exo_app)
add_test(NAME engine COMMAND exodus_engine_tests)

# Runs the real application without a window. Needs any Vulkan 1.3 driver; a software one is enough for correctness.
option(EXODUS_GPU_TESTS "Run tests that need a Vulkan driver" ON)
if(EXODUS_GPU_TESTS)
    add_test(NAME render_smoke COMMAND exodus --headless --size 640x400 --frames 8 --fixed-delta 0.016
             --validation --screenshot ${CMAKE_BINARY_DIR}/captures/smoke.png
             --benchmark ${CMAKE_BINARY_DIR}/captures/smoke.csv)
    set_tests_properties(render_smoke PROPERTIES TIMEOUT 120)
endif()
