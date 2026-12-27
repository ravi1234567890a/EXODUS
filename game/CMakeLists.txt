# The rules of the game: no window, GPU or entity code, so they build and test anywhere.
file(GLOB gameplay_srcs CONFIGURE_DEPENDS gameplay/*.cpp gameplay/*.h)
add_library(exo_gameplay STATIC ${gameplay_srcs})
target_include_directories(exo_gameplay PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(exo_gameplay PUBLIC exo_core exo_world)

# Flying the ship. No window or GPU code, so the CPU-only tests can link it.
file(GLOB flight CONFIGURE_DEPENDS flight/*.cpp flight/*.h)
add_library(exo_flight STATIC ${flight})
target_include_directories(exo_flight PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(exo_flight PUBLIC exo_physics exo_platform)

# What makes each world its own: data and motion, no window or GPU code.
file(GLOB place CONFIGURE_DEPENDS place/*.cpp place/*.h)
add_library(exo_place STATIC ${place})
target_include_directories(exo_place PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(exo_place PUBLIC exo_core exo_world)

# What is heard when. No window or GPU code either.
file(GLOB sound CONFIGURE_DEPENDS sound/*.cpp sound/*.h)
add_library(exo_soundscape STATIC ${sound})
target_include_directories(exo_soundscape PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(exo_soundscape PUBLIC exo_audio)

file(GLOB srcs CONFIGURE_DEPENDS *.cpp *.h)
add_executable(exodus ${srcs})
target_link_libraries(exodus PRIVATE exo_app exo_gameplay exo_flight exo_landscape exo_planet exo_ecosystem exo_scatter exo_soundscape exo_universe exo_place)
target_compile_definitions(exodus PRIVATE EXODUS_SOURCE_ASSETS="${CMAKE_SOURCE_DIR}/assets"
    EXODUS_SOURCE_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
# The data the planet needs, beside the program. Textures are fetched separately and are not copied.
add_custom_command(TARGET exodus POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets/terrain $<TARGET_FILE_DIR:exodus>/assets/terrain
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets/materials $<TARGET_FILE_DIR:exodus>/assets/materials
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets/ecosystem $<TARGET_FILE_DIR:exodus>/assets/ecosystem
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets/scatter $<TARGET_FILE_DIR:exodus>/assets/scatter
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets/places $<TARGET_FILE_DIR:exodus>/assets/places
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets/fonts $<TARGET_FILE_DIR:exodus>/assets/fonts
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_SOURCE_DIR}/assets/models_anchors.ini
            $<TARGET_FILE_DIR:exodus>/assets/models_anchors.ini
    VERBATIM)
exodus_add_shaders(shaders)
add_dependencies(exodus shaders)
# Mission and tuning files go beside the executable, where players and testers can change them.
add_custom_command(TARGET exodus POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/data $<TARGET_FILE_DIR:exodus>/data)
set_target_properties(exodus PROPERTIES OUTPUT_NAME Exodus)
set_property(DIRECTORY ${CMAKE_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT exodus)
