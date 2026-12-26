cmake_minimum_required(VERSION 3.20)

# Use static CRT on MSVC so the DLL and tests have zero external runtime dependencies.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(LUAW_VERSION "1.0.0" CACHE STRING "Semantic version (X.Y.Z) embedded into Win32 VERSIONINFO")
project(luaw-aircraft-photos VERSION "${LUAW_VERSION}" LANGUAGES C)

include(CTest)

add_library(photo_core STATIC
    src/photo_core.c
)

target_include_directories(photo_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

if(MSVC)
    target_compile_options(photo_core PUBLIC /W4 /utf-8)
else()
    target_compile_options(photo_core PUBLIC -Wall -Wextra)
endif()

configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/src/luaw_photos.rc.in
    ${CMAKE_CURRENT_BINARY_DIR}/luaw_photos.rc
    @ONLY
)

add_library(luaw_photos SHARED
    src/gdext_proxy.c
    ${CMAKE_CURRENT_BINARY_DIR}/luaw_photos.rc
)

target_link_libraries(luaw_photos PRIVATE photo_core)

set_target_properties(luaw_photos PROPERTIES
    PREFIX ""
    OUTPUT_NAME "libluawgeometry.windows.template_release.x86_64"
)

if(MINGW)
    target_link_options(luaw_photos PRIVATE -static -static-libgcc)
endif()

if(BUILD_TESTING)
    add_executable(test_photo_core
        tests/test_photo_core.c
    )
    target_link_libraries(test_photo_core PRIVATE photo_core)
    if(MINGW)
        target_link_options(test_photo_core PRIVATE -static -static-libgcc)
    endif()
    add_test(NAME test_photo_core COMMAND test_photo_core)
endif()
