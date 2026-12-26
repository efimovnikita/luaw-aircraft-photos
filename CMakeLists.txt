cmake_minimum_required(VERSION 3.20)

# Use static CRT on MSVC so the DLL and tests have zero external runtime dependencies.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(LUAW_VERSION "1.0.0" CACHE STRING "Semantic version (X.Y.Z) embedded into Win32 VERSIONINFO")
project(luaw-aircraft-photos VERSION "${LUAW_VERSION}" LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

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

# Companion App HTTP library (reusable in unit/integration tests)
add_library(luaw_companion_lib STATIC
    src/core/steam_locator.cpp
    src/core/dll_inspector.cpp
    src/core/photo_library.cpp
    src/core/wikimedia_client.cpp
    src/companion/api_routes.cpp
)

target_include_directories(luaw_companion_lib PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)

target_link_libraries(luaw_companion_lib PUBLIC
    photo_core
    winhttp
    ws2_32
    bcrypt
    advapi32
    version
    ole32
    shell32
)

target_compile_definitions(luaw_companion_lib PUBLIC
    _WIN32_WINNT=0x0A00
    LUAW_VERSION="${LUAW_VERSION}"
)

if(MSVC)
    target_compile_options(luaw_companion_lib PUBLIC /W4 /utf-8 /EHsc)
    target_compile_options(luaw_companion_lib PRIVATE /external:I ${CMAKE_CURRENT_SOURCE_DIR}/third_party /external:W0)
else()
    target_compile_options(luaw_companion_lib PUBLIC -Wall -Wextra)
endif()

# Embed web_assets/index.html into a generated header (byte array, avoids MSVC C2026 limit)
set(EMBEDDED_INDEX_HPP "${CMAKE_CURRENT_BINARY_DIR}/embedded_index.hpp")
add_custom_command(
    OUTPUT "${EMBEDDED_INDEX_HPP}"
    COMMAND ${CMAKE_COMMAND}
        -DINPUT_FILE=${CMAKE_CURRENT_SOURCE_DIR}/src/companion/web_assets/index.html
        -DOUTPUT_FILE=${EMBEDDED_INDEX_HPP}
        -DSYMBOL_NAME=kEmbeddedIndexHtml
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_html.cmake
    DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/src/companion/web_assets/index.html
        ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_html.cmake
    COMMENT "Embedding Companion App web UI"
)

configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/src/companion/companion.rc.in
    ${CMAKE_CURRENT_BINARY_DIR}/companion.rc
    @ONLY
)

add_executable(luaw-aircraft-photos WIN32
    src/companion/main.cpp
    ${EMBEDDED_INDEX_HPP}
    ${CMAKE_CURRENT_BINARY_DIR}/companion.rc
)

target_include_directories(luaw-aircraft-photos PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR}
)

target_link_libraries(luaw-aircraft-photos PRIVATE
    luaw_companion_lib
    shell32
)

if(MSVC)
    target_link_options(luaw-aircraft-photos PRIVATE /MANIFEST:NO)
elseif(MINGW)
    target_link_options(luaw-aircraft-photos PRIVATE -static -static-libgcc -static-libstdc++ -municode)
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

    # Tiny dummy DLLs with real Win32 VERSIONINFO resources for DLL inspector tests
    add_library(fixture_original_v1 SHARED
        tests/fixtures/dummy_dll.cpp
        tests/fixtures/original_v1.rc
    )
    add_library(fixture_original_v2 SHARED
        tests/fixtures/dummy_dll.cpp
        tests/fixtures/original_v2.rc
    )
    add_library(fixture_mod_v100 SHARED
        tests/fixtures/dummy_dll.cpp
        tests/fixtures/mod_v100.rc
    )
    add_library(fixture_mod_v110 SHARED
        tests/fixtures/dummy_dll.cpp
        tests/fixtures/mod_v110.rc
    )

    add_executable(test_companion
        tests/test_companion.cpp
    )
    target_link_libraries(test_companion PRIVATE luaw_companion_lib)
    if(MSVC)
        target_compile_options(test_companion PRIVATE /external:I ${CMAKE_CURRENT_SOURCE_DIR}/third_party /external:W0)
    endif()
    if(MINGW)
        target_link_options(test_companion PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
    target_compile_definitions(test_companion PRIVATE
        FIXTURE_ORIGINAL_V1="$<TARGET_FILE:fixture_original_v1>"
        FIXTURE_ORIGINAL_V2="$<TARGET_FILE:fixture_original_v2>"
        FIXTURE_MOD_V100="$<TARGET_FILE:fixture_mod_v100>"
        FIXTURE_MOD_V110="$<TARGET_FILE:fixture_mod_v110>"
        COMPANION_INDEX_HTML_PATH="${CMAKE_CURRENT_SOURCE_DIR}/src/companion/web_assets/index.html"
    )
    add_dependencies(test_companion
        fixture_original_v1
        fixture_original_v2
        fixture_mod_v100
        fixture_mod_v110
    )
    add_test(NAME test_companion COMMAND test_companion)
endif()
