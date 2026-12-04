cmake_minimum_required(VERSION 3.20)

project(BucharestLite
    VERSION 1.10.0
    DESCRIPTION "Bucharest Lite - open-source non-linear video editor"
    LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(BL_BUILD_TESTS "Build unit tests" ON)
option(BL_ENABLE_TSAN "Enable ThreadSanitizer" OFF)
option(BL_BUILD_PLUGINS "Build dlopen-loadable codec plugins" ON)
option(BL_BUILD_EXPORT "Build export pipeline (bl_export)" OFF)
option(BL_BUILD_UI "Build Qt6 GUI (bl_ui)" ON)
option(BL_BUILD_FREE0R "Build frei0r plugin adapter" OFF)
option(BL_BUILD_OPENFX "Build openfx plugin adapter" OFF)
option(BL_BUILD_LADSPA "Build LADSPA audio plugin host" OFF)
option(BL_BUILD_OCIO "Build OpenColorIO color management support" OFF)
option(BL_BUILD_RUBBERBAND "Build Rubberband pitch compensation support" OFF)

if(BL_ENABLE_TSAN)
    if(NOT (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang"))
        message(FATAL_ERROR "BL_ENABLE_TSAN requires GCC or Clang")
    endif()
    add_compile_options(-fsanitize=thread -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=thread)
endif()

include(FetchContent)

list(PREPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)

# ---------------------------------------------------------------------------
# Where the distro-packaged codec plugins get installed, and where the app
# looks for them at runtime. These must be the same string, so derive both
# from one variable instead of hardcoding a path in C++ and again in the
# install() rules (which is how they drifted before).
#
# GNUInstallDirs matters here: it yields the multiarch triplet on Debian and
# Ubuntu ("lib/x86_64-linux-gnu") and plain "lib" elsewhere, which is what
# each distro expects for arch-dependent files. Note that putting these .so
# files under share/ is a Debian policy violation (FSH, "arch-dependent-file-
# in-usr-share") and lintian rejects it.
#
# Deriving from CMAKE_INSTALL_PREFIX also fixes Flatpak, where the prefix is
# /app rather than /usr: a hardcoded /usr/share/bucharest-lite/plugins root
# silently finds no plugins at all inside the sandbox.
# ---------------------------------------------------------------------------
include(GNUInstallDirs)
set(BL_SYSTEM_PLUGIN_DIR "${CMAKE_INSTALL_FULL_LIBDIR}/bucharest-lite/plugins"
    CACHE PATH "Install destination for the distro-shipped codec plugins")
message(STATUS "BucharestLite: codec plugins install to ${BL_SYSTEM_PLUGIN_DIR}")

find_package(nlohmann_json 3.2.0 QUIET)
if(NOT TARGET nlohmann_json::nlohmann_json)
    find_path(BL_NLOHMANN_INCLUDE_DIR nlohmann/json.hpp)
endif()
if(BL_NLOHMANN_INCLUDE_DIR AND NOT TARGET nlohmann_json::nlohmann_json)
    message(STATUS "nlohmann_json: using system headers at ${BL_NLOHMANN_INCLUDE_DIR}")
    add_library(nlohmann_json::nlohmann_json INTERFACE IMPORTED)
    set_target_properties(nlohmann_json::nlohmann_json PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "${BL_NLOHMANN_INCLUDE_DIR}"
    )
endif()
set(BL_VENDORED_NLOHMANN_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
if(NOT TARGET nlohmann_json::nlohmann_json AND EXISTS ${BL_VENDORED_NLOHMANN_DIR}/nlohmann/json.hpp)
    message(STATUS "nlohmann_json: using vendored header at ${BL_VENDORED_NLOHMANN_DIR}")
    add_library(nlohmann_json::nlohmann_json INTERFACE IMPORTED)
    set_target_properties(nlohmann_json::nlohmann_json PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "${BL_VENDORED_NLOHMANN_DIR}"
    )
endif()
if(NOT TARGET nlohmann_json::nlohmann_json)
    message(STATUS "nlohmann_json: using FetchContent")
    FetchContent_Declare(
        nlohmann_json
        URL https://github.com/nlohmann/json/archive/refs/tags/v3.11.3.tar.gz
    )
    FetchContent_MakeAvailable(nlohmann_json)
endif()

function(bl_enable_warnings target)
    if(MSVC)
        # Source files are UTF-8; pin the source/execution charset so non-ASCII
        # string literals compile identically on every host (and C4819 stays
        # off under /WX).
        target_compile_options(${target} PRIVATE /W4 /WX /permissive- /utf-8)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
endfunction()

add_subdirectory(src/core)
add_subdirectory(src/timeline)
add_subdirectory(src/render)
add_subdirectory(src/audio)

if(BL_BUILD_PLUGINS)
    add_subdirectory(src/plugins)
endif()

if(BL_BUILD_EXPORT)
    add_subdirectory(src/export)
endif()

if(BL_BUILD_UI)
    find_package(Qt6 QUIET COMPONENTS Widgets)
    if(Qt6_FOUND)
        add_subdirectory(src/ui)
    endif()
endif()

if(BL_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/bucharest-lite.desktop
        DESTINATION share/applications)

install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/com.github.harlemi.bucharestlite.metainfo.xml
        DESTINATION share/metainfo)

install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/hicolor
        DESTINATION share/icons)

if(WIN32)
    include(${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/CMakeLists.txt)
endif()
