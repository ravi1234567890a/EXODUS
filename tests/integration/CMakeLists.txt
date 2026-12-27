# Whole-program tests: pictures against references, and window behaviour. See TESTING.md.
add_library(exodus_image_compare STATIC image_compare.cpp image_compare.h)
target_link_libraries(exodus_image_compare PUBLIC exo_platform PRIVATE SDL3::SDL3-static)
add_executable(exodus_compare_images compare_images.cpp)
target_link_libraries(exodus_compare_images PRIVATE exodus_image_compare)
add_executable(exodus_integration_tests ../main.cpp image_compare_test.cpp)
target_link_libraries(exodus_integration_tests PRIVATE exodus_image_compare)
add_test(NAME image_compare COMMAND exodus_integration_tests)

if(TARGET exo_planet AND TARGET exo_terrain AND TARGET exo_streaming)
    add_executable(exodus_world_tests ../main.cpp planet_streaming_test.cpp)
    target_link_libraries(exodus_world_tests PRIVATE exo_planet exo_terrain exo_streaming)
    add_test(NAME planet_streaming COMMAND exodus_world_tests)
    set_tests_properties(planet_streaming PROPERTIES TIMEOUT 600)
    if(EXODUS_SANITIZER)
        target_compile_definitions(exodus_world_tests PRIVATE EXO_TEST_SANITIZED)
    endif()
endif()

if(NOT EXODUS_GPU_TESTS)
    return()
endif()

# The references were rendered on Mesa's software driver. Other drivers differ slightly along edges.
add_test(NAME render_reference COMMAND exodus_compare_images
         ${CMAKE_CURRENT_SOURCE_DIR}/references/smoke.png ${CMAKE_BINARY_DIR}/captures/smoke.png
         ${CMAKE_BINARY_DIR}/captures/smoke-difference.png)
set_tests_properties(render_reference PROPERTIES FIXTURES_REQUIRED smoke_picture)

# In a directory of its own: the test damages the shaders next to it.
add_executable(exodus_window_tests window_scenarios.cpp)
target_link_libraries(exodus_window_tests PRIVATE exo_app exodus_image_compare SDL3::SDL3-static)
set_target_properties(exodus_window_tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/window_tests)
set(flat ${CMAKE_CURRENT_BINARY_DIR}/flat_color.comp.spv)
add_custom_command(OUTPUT ${flat}
    COMMAND ${EXODUS_GLSLANG_COMMAND} -V --target-env vulkan1.3 -I${CMAKE_SOURCE_DIR}/shaders -o ${flat}
            ${CMAKE_CURRENT_SOURCE_DIR}/shaders/flat_color.comp
    DEPENDS shaders/flat_color.comp ${CMAKE_SOURCE_DIR}/shaders/shared/scene.h ${CMAKE_SOURCE_DIR}/shaders/common.glsl
    VERBATIM)
target_sources(exodus_window_tests PRIVATE ${flat})
add_dependencies(exodus_window_tests shaders)

set(arguments ${EXODUS_SHADER_OUT} ${flat} ${CMAKE_BINARY_DIR}/captures/window)
find_program(OPENBOX openbox)
if(WIN32)
    add_test(NAME window_scenarios COMMAND exodus_window_tests ${arguments})
elseif(XVFB_RUN AND OPENBOX)
    add_test(NAME window_scenarios COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/run_with_window_manager.sh
             $<TARGET_FILE:exodus_window_tests> ${arguments})
elseif(XVFB_RUN)
    add_test(NAME window_scenarios COMMAND ${XVFB_RUN} -a -s "-screen 0 1280x800x24"
             $<TARGET_FILE:exodus_window_tests> ${arguments} --no-window-manager)
endif()
if(TEST window_scenarios)
    set_tests_properties(window_scenarios PROPERTIES TIMEOUT 180 RESOURCE_LOCK display)
    if(EXODUS_SANITIZER)
        set_tests_properties(window_scenarios PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
    endif()
endif()

# The screenshot tool (shoot.cpp): built with the tests so that it keeps compiling, but run by hand.
set(g ${CMAKE_SOURCE_DIR}/game)
add_executable(exodus_shoot shoot.cpp ${g}/planet_view.cpp ${g}/creature_view.cpp ${g}/scenery.cpp
    ${g}/ship_mode.cpp ${g}/play_view.cpp ${g}/prop_model.cpp ${g}/hud.cpp ${g}/model_mesh.cpp ${g}/wreck_view.cpp ${g}/station_view.cpp ${g}/sky_view.cpp
    ${g}/place_view.cpp)
target_include_directories(exodus_shoot PRIVATE ${g})
target_link_libraries(exodus_shoot PRIVATE exo_app exo_landscape exo_planet exo_ecosystem exo_scatter exo_gameplay exo_flight
    exo_universe exo_place SDL3::SDL3-static)
target_compile_definitions(exodus_shoot PRIVATE EXODUS_SOURCE_ASSETS="${CMAKE_SOURCE_DIR}/assets" EXODUS_SOURCE_DATA="${g}/data")
add_dependencies(exodus_shoot shaders)
set_target_properties(exodus_shoot PROPERTIES RUNTIME_OUTPUT_DIRECTORY $<TARGET_FILE_DIR:exodus>)

# The first loop of the game, played with keys and mouse.
set(game ${CMAKE_SOURCE_DIR}/game)
add_executable(exodus_game_loop game_loop.cpp ${game}/planet_view.cpp ${game}/creature_view.cpp ${game}/scenery.cpp
    ${game}/ship_mode.cpp ${game}/play_view.cpp ${game}/prop_model.cpp ${game}/hud.cpp
    ${game}/model_mesh.cpp ${game}/wreck_view.cpp ${game}/station_view.cpp)
target_include_directories(exodus_game_loop PRIVATE ${game})
target_link_libraries(exodus_game_loop PRIVATE exo_app exo_landscape exo_planet exo_ecosystem exo_scatter exo_gameplay
    exo_flight SDL3::SDL3-static)
target_compile_definitions(exodus_game_loop PRIVATE EXODUS_SOURCE_ASSETS="${CMAKE_SOURCE_DIR}/assets"
    EXODUS_SOURCE_DATA="${game}/data")
add_dependencies(exodus_game_loop shaders)
set_target_properties(exodus_game_loop PROPERTIES RUNTIME_OUTPUT_DIRECTORY $<TARGET_FILE_DIR:exodus>)
# Instrumented, the wrecks and the climb to orbit would take longer than the timeout.
set(game_loop_arguments ${CMAKE_BINARY_DIR}/captures/game_loop)
if(EXODUS_SANITIZER)
    list(APPEND game_loop_arguments --no-story)
endif()
add_test(NAME game_loop COMMAND exodus_game_loop ${game_loop_arguments})
set_tests_properties(game_loop PROPERTIES TIMEOUT 1500 RUN_SERIAL TRUE)
if(EXODUS_SANITIZER)
    set_tests_properties(game_loop PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
endif()

# Travel between bodies: the world around the ship destroyed and built again. It runs under the
# sanitizers too: that is where something still used after its world is gone would show.
add_executable(exodus_world_rebuild world_rebuild.cpp ${game}/voyage.cpp ${game}/sky_view.cpp ${game}/body_world.cpp ${game}/planet_view.cpp
    ${game}/place_view.cpp
    ${game}/creature_view.cpp ${game}/scenery.cpp ${game}/ship_mode.cpp ${game}/play_view.cpp ${game}/prop_model.cpp ${game}/hud.cpp
    ${game}/model_mesh.cpp ${game}/wreck_view.cpp ${game}/station_view.cpp)
target_include_directories(exodus_world_rebuild PRIVATE ${game})
target_link_libraries(exodus_world_rebuild PRIVATE exo_app exo_landscape exo_planet exo_ecosystem exo_scatter
    exo_gameplay exo_flight exo_universe exo_place SDL3::SDL3-static)
target_compile_definitions(exodus_world_rebuild PRIVATE EXODUS_SOURCE_ASSETS="${CMAKE_SOURCE_DIR}/assets"
    EXODUS_SOURCE_DATA="${game}/data")
add_dependencies(exodus_world_rebuild shaders)
set_target_properties(exodus_world_rebuild PROPERTIES RUNTIME_OUTPUT_DIRECTORY $<TARGET_FILE_DIR:exodus>)
add_test(NAME world_rebuild COMMAND exodus_world_rebuild ${CMAKE_BINARY_DIR}/captures)
set_tests_properties(world_rebuild PROPERTIES TIMEOUT 900)
if(EXODUS_SANITIZER)
    # Thirteen worlds built under instrumentation.
    set_tests_properties(world_rebuild PROPERTIES TIMEOUT 3600 ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
endif()

# A visit to the station: dock, trade and cast off. Short, so it runs under the sanitizers too.
add_executable(exodus_station_visit station_visit.cpp ${game}/planet_view.cpp ${game}/creature_view.cpp
    ${game}/scenery.cpp ${game}/ship_mode.cpp ${game}/play_view.cpp ${game}/prop_model.cpp ${game}/hud.cpp ${game}/model_mesh.cpp
    ${game}/wreck_view.cpp ${game}/station_view.cpp)
target_include_directories(exodus_station_visit PRIVATE ${game})
target_link_libraries(exodus_station_visit PRIVATE exo_app exo_landscape exo_planet exo_ecosystem exo_scatter
    exo_gameplay exo_flight SDL3::SDL3-static)
target_compile_definitions(exodus_station_visit PRIVATE EXODUS_SOURCE_ASSETS="${CMAKE_SOURCE_DIR}/assets"
    EXODUS_SOURCE_DATA="${game}/data")
add_dependencies(exodus_station_visit shaders)
set_target_properties(exodus_station_visit PROPERTIES RUNTIME_OUTPUT_DIRECTORY $<TARGET_FILE_DIR:exodus>)
add_test(NAME station_visit COMMAND exodus_station_visit ${CMAKE_BINARY_DIR}/captures/station)
set_tests_properties(station_visit PROPERTIES TIMEOUT 900)
if(EXODUS_SANITIZER)
    set_tests_properties(station_visit PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
endif()

# The game's planet, flown from orbit to the ground and back under validation. Not in instrumented builds: terrain
# arrives there too slowly for a flight on a fixed clock, and the run takes over ten minutes. planet_smoke runs the game
# under the sanitizers, and planet_streaming the streaming.
if(EXODUS_SANITIZER)
    return()
endif()
add_executable(exodus_descent_test planet_descent.cpp ${CMAKE_SOURCE_DIR}/game/planet_view.cpp
    ${CMAKE_SOURCE_DIR}/game/creature_view.cpp ${CMAKE_SOURCE_DIR}/game/scenery.cpp
    ${CMAKE_SOURCE_DIR}/game/model_mesh.cpp)
target_include_directories(exodus_descent_test PRIVATE ${CMAKE_SOURCE_DIR}/game)
target_link_libraries(exodus_descent_test PRIVATE exo_app exo_landscape exo_planet exo_ecosystem exo_scatter
    SDL3::SDL3-static)
target_compile_definitions(exodus_descent_test PRIVATE EXODUS_SOURCE_ASSETS="${CMAKE_SOURCE_DIR}/assets")
add_dependencies(exodus_descent_test shaders)
# Its shaders are the ones beside the game.
set_target_properties(exodus_descent_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY $<TARGET_FILE_DIR:exodus>)
add_test(NAME planet_descent COMMAND exodus_descent_test ${CMAKE_BINARY_DIR}/captures)
set_tests_properties(planet_descent PROPERTIES TIMEOUT 900)

# The flight runs on a fixed clock, so streaming must not be starved of cores by tests running beside it.
set_tests_properties(planet_descent PROPERTIES RUN_SERIAL TRUE)
