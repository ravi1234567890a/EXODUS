# The rules of the game: no window, GPU or entity code, so they build and test anywhere.
file(GLOB gameplay_srcs CONFIGURE_DEPENDS gameplay/*.cpp gameplay/*.h)
add_library(exo_gameplay STATIC ${gameplay_srcs})
target_include_directories(exo_gameplay PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(exo_gameplay PUBLIC exo_core exo_world)

file(GLOB srcs CONFIGURE_DEPENDS *.cpp *.h)
add_executable(exodus ${srcs})
target_link_libraries(exodus PRIVATE exo_app exo_gameplay)
exodus_add_shaders(shaders)
add_dependencies(exodus shaders)
# Mission and tuning files go beside the executable, where players and testers can change them.
add_custom_command(TARGET exodus POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/data $<TARGET_FILE_DIR:exodus>/data)
set_target_properties(exodus PROPERTIES OUTPUT_NAME Exodus)
set_property(DIRECTORY ${CMAKE_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT exodus)
