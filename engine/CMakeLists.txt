# Each subsystem is its own static library, so an illegal dependency fails to link.
function(exodus_module name)
    cmake_parse_arguments(ARG "" "" "DEPS;PRIVATE_DEPS" ${ARGN})
    file(GLOB srcs CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${name}/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/${name}/*.h)
    add_library(exo_${name} STATIC ${srcs})
    target_include_directories(exo_${name} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(exo_${name} PUBLIC exodus_options tp_headers ${ARG_DEPS} PRIVATE ${ARG_PRIVATE_DEPS})
    set_target_properties(exo_${name} PROPERTIES FOLDER engine)
endfunction()

exodus_module(core DEPS Threads::Threads)
exodus_module(jobs DEPS exo_core)
exodus_module(ecs DEPS exo_core)
exodus_module(world DEPS exo_core)
exodus_module(assets DEPS exo_jobs)

# Team modules; each appears once its directory has sources. Keep them free of GPU and window code.
function(exodus_team_module name)
    file(GLOB found CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${name}/*.cpp)
    if(found)
        exodus_module(${name} ${ARGN})
    endif()
endfunction()
exodus_team_module(noise DEPS exo_core)                    # Planet Generation
exodus_team_module(planet DEPS exo_world exo_noise)        # Planet Generation
exodus_team_module(terrain DEPS exo_world exo_jobs)        # Terrain and LOD
exodus_team_module(streaming DEPS exo_world exo_jobs)      # Streaming
exodus_team_module(scatter DEPS exo_world exo_noise exo_planet exo_terrain exo_streaming) # Scenery
exodus_team_module(ecosystem DEPS exo_world exo_planet)    # Ecosystems
exodus_team_module(physics DEPS exo_world)                 # Spaceflight
exodus_team_module(universe DEPS exo_world)                # Universe
exodus_team_module(landscape DEPS exo_terrain exo_streaming) # Lead: joins the modules above
# World generation is nearly all arithmetic. Unoptimised, it takes the sanitizer tests close to the CI time limit, so
# Debug builds of it are optimised too. The sanitizers still check it, and the generated world is the same.
if(NOT MSVC)
    foreach(module noise planet)
        if(TARGET exo_${module})
            target_compile_options(exo_${module} PRIVATE $<$<CONFIG:Debug>:-O2>)
        endif()
    endforeach()
endif()
# Visual Studio has no way to switch AVX2 on for part of a file, and without the switch it mixes old-style SSE
# instructions into the AVX2 kernel. The processor then stalls between the two: terrain patches took five times as long.
if(MSVC AND TARGET exo_planet)
    set_source_files_properties(planet/earthlike_avx2.cpp PROPERTIES COMPILE_OPTIONS /arch:AVX2)
endif()
# Terrain's water shares its wave description with the shaders.
target_include_directories(exo_terrain PUBLIC ${CMAKE_SOURCE_DIR}/shaders)

exodus_module(platform DEPS exo_core PRIVATE_DEPS SDL3::SDL3-static)
exodus_module(audio DEPS exo_core PRIVATE_DEPS SDL3::SDL3-static) # mixing and the speakers
exodus_module(gpu DEPS exo_platform tp_graphics)
exodus_module(render DEPS exo_gpu exo_assets exo_world exo_terrain)
exodus_module(app DEPS exo_render exo_ecs exo_jobs)
# shared/*.h holds the structures that C++ and shaders both use.
target_include_directories(exo_render PUBLIC ${CMAKE_SOURCE_DIR}/shaders)
if(WIN32)
    target_link_libraries(exo_core PRIVATE dbghelp)
endif()
