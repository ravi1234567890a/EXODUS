# Flying the ship. No window or GPU code, so the CPU-only tests can link it.
file(GLOB flight CONFIGURE_DEPENDS flight/*.cpp flight/*.h)
add_library(exo_flight STATIC ${flight})
target_include_directories(exo_flight PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(exo_flight PUBLIC exo_physics exo_platform)

file(GLOB srcs CONFIGURE_DEPENDS *.cpp *.h)
add_executable(exodus ${srcs})
target_link_libraries(exodus PRIVATE exo_app exo_flight exo_landscape exo_planet)
target_compile_definitions(exodus PRIVATE EXODUS_SOURCE_ASSETS="${CMAKE_SOURCE_DIR}/assets")
# The data the planet needs, beside the program. Textures are fetched separately and are not copied.
add_custom_command(TARGET exodus POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets/terrain $<TARGET_FILE_DIR:exodus>/assets/terrain
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets/materials $<TARGET_FILE_DIR:exodus>/assets/materials
    VERBATIM)
exodus_add_shaders(shaders)
add_dependencies(exodus shaders)
set_target_properties(exodus PROPERTIES OUTPUT_NAME Exodus)
set_property(DIRECTORY ${CMAKE_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT exodus)
