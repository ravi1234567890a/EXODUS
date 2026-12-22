# Compiles shaders/*.{vert,frag,comp,...} to SPIR-V next to the executable.
find_program(EXODUS_GLSLANG NAMES glslang glslangValidator
    HINTS $ENV{VULKAN_SDK}/Bin $ENV{VULKAN_SDK}/bin)

if(NOT EXODUS_GLSLANG)
    if(EXODUS_FETCH_GLSLANG)
        set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
        set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
        set(ENABLE_HLSL OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(glslang
            GIT_REPOSITORY https://github.com/KhronosGroup/glslang.git
            GIT_TAG 15.1.0 GIT_SHALLOW ON EXCLUDE_FROM_ALL SYSTEM)
        FetchContent_MakeAvailable(glslang)
        set(EXODUS_GLSLANG_COMMAND $<TARGET_FILE:glslang-standalone>)
        set(EXODUS_GLSLANG_TARGET glslang-standalone)
    else()
        message(FATAL_ERROR
            "No GLSL compiler found. Install the Vulkan SDK (https://vulkan.lunarg.com), "
            "or configure with -DEXODUS_FETCH_GLSLANG=ON to build one from source.")
    endif()
else()
    set(EXODUS_GLSLANG_COMMAND ${EXODUS_GLSLANG})
endif()

# Visual Studio puts executables in bin/<configuration>.
if(CMAKE_CONFIGURATION_TYPES)
    set(EXODUS_SHADER_OUT ${CMAKE_BINARY_DIR}/bin/$<CONFIG>/shaders)
else()
    set(EXODUS_SHADER_OUT ${CMAKE_BINARY_DIR}/bin/shaders)
endif()

function(exodus_add_shaders target)
    file(GLOB_RECURSE includes CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/shaders/*.glsl ${CMAKE_SOURCE_DIR}/shaders/*.h)
    file(GLOB_RECURSE sources CONFIGURE_DEPENDS
        ${CMAKE_SOURCE_DIR}/shaders/*.vert ${CMAKE_SOURCE_DIR}/shaders/*.frag
        ${CMAKE_SOURCE_DIR}/shaders/*.comp ${CMAKE_SOURCE_DIR}/shaders/*.task ${CMAKE_SOURCE_DIR}/shaders/*.mesh
        ${CMAKE_SOURCE_DIR}/shaders/*.rgen ${CMAKE_SOURCE_DIR}/shaders/*.rmiss ${CMAKE_SOURCE_DIR}/shaders/*.rchit)
    set(outputs)
    foreach(src IN LISTS sources)
        file(RELATIVE_PATH rel ${CMAKE_SOURCE_DIR}/shaders ${src})
        set(out ${EXODUS_SHADER_OUT}/${rel}.spv)
        get_filename_component(subdir ${rel} DIRECTORY)
        set(outdir ${EXODUS_SHADER_OUT}/${subdir})
        add_custom_command(OUTPUT ${out}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${outdir}
            COMMAND ${EXODUS_GLSLANG_COMMAND} -V --target-env vulkan1.3
                    $<$<CONFIG:Debug>:-g> -I${CMAKE_SOURCE_DIR}/shaders -o ${out}.tmp ${src}
            COMMAND ${CMAKE_COMMAND} -E rename ${out}.tmp ${out} # a running program never sees half a file
            DEPENDS ${src} ${includes} ${EXODUS_GLSLANG_TARGET}
            COMMENT "Shader ${rel}" VERBATIM COMMAND_EXPAND_LISTS)
        list(APPEND outputs ${out})
    endforeach()
    add_custom_target(${target} DEPENDS ${outputs})
endfunction()
