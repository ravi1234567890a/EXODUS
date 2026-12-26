# See PERFORMANCE.md. Speed is never tested by CTest: shared machines give no meaningful times.
if(NOT (TARGET exo_planet AND TARGET exo_terrain))
    return()
endif()
add_library(exodus_world_measure STATIC world_benchmark.cpp world_benchmark.h)
target_link_libraries(exodus_world_measure PRIVATE exo_planet exo_terrain)
add_executable(exodus_world_benchmark world_benchmark_main.cpp)
target_link_libraries(exodus_world_benchmark PRIVATE exodus_world_measure)

# The program that people run on the target machine. Its CTest run only proves that it works.
add_executable(exodus_laptop_test laptop_test.cpp)
target_link_libraries(exodus_laptop_test PRIVATE exo_app exodus_world_measure SDL3::SDL3-static)
set_target_properties(exodus_laptop_test PROPERTIES OUTPUT_NAME EXODUS-Test)
add_dependencies(exodus_laptop_test shaders)
if(EXODUS_GPU_TESTS)
    set(arguments --quick --output ${CMAKE_BINARY_DIR}/captures/laptop)
    if(WIN32)
        add_test(NAME laptop_test COMMAND exodus_laptop_test ${arguments})
    elseif(XVFB_RUN)
        add_test(NAME laptop_test COMMAND ${XVFB_RUN} -a -s "-screen 0 1280x800x24" $<TARGET_FILE:exodus_laptop_test>
                 ${arguments})
    endif()
    if(TEST laptop_test)
        set_tests_properties(laptop_test PROPERTIES TIMEOUT 300)
        if(EXODUS_SANITIZER)
            set_tests_properties(laptop_test PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
        endif()
    endif()
endif()

# One virtual display at a time: `xvfb-run -a` can race for a display number under `ctest --parallel`.
if(TEST laptop_test)
    set_property(TEST laptop_test APPEND PROPERTY RESOURCE_LOCK display)
endif()
