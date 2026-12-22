# exodus_options: linked by every first-party target.
add_library(exodus_options INTERFACE)

if(MSVC)
    # /fp:precise plus no contraction keeps procedural generation identical across compilers.
    target_compile_options(exodus_options INTERFACE /W4 /permissive- /utf-8 /MP /fp:precise /Zc:__cplusplus)
    target_compile_definitions(exodus_options INTERFACE _CRT_SECURE_NO_WARNINGS)
    if(EXODUS_WARNINGS_AS_ERRORS)
        target_compile_options(exodus_options INTERFACE /WX)
    endif()
else()
    target_compile_options(exodus_options INTERFACE
        -Wall -Wextra -Wpedantic -Wshadow -Wno-missing-field-initializers -ffp-contract=off)
    if(EXODUS_WARNINGS_AS_ERRORS)
        target_compile_options(exodus_options INTERFACE -Werror)
    endif()
endif()

if(WIN32)
    target_compile_definitions(exodus_options INTERFACE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

if(MINGW)
    # One self-contained executable; the runtime DLLs are not on a player's machine.
    add_link_options(-static)
endif()

if(EXODUS_SANITIZER AND NOT MSVC)
    add_compile_options(-fsanitize=${EXODUS_SANITIZER} -fno-omit-frame-pointer)
    add_link_options(-fsanitize=${EXODUS_SANITIZER})
endif()
