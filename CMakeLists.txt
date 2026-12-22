cmake_minimum_required(VERSION 3.25)
project(Exodus VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

option(EXODUS_BUILD_TESTS "Build unit and GPU tests" ON)
option(EXODUS_WARNINGS_AS_ERRORS "Treat warnings in our own code as errors" ON)
option(EXODUS_FETCH_GLSLANG "Build glslang from source when no shader compiler is installed" OFF)
set(EXODUS_SANITIZER "" CACHE STRING "Sanitizer for GCC/Clang builds: address, thread or undefined")

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

list(APPEND CMAKE_MODULE_PATH ${CMAKE_SOURCE_DIR}/cmake)
include(CompilerOptions)
include(Dependencies)
include(Shaders)

add_subdirectory(engine)
add_subdirectory(game)

if(EXODUS_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
