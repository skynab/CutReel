cmake_minimum_required(VERSION 3.24)

project(CutReel
    VERSION 0.8.0
    DESCRIPTION "A non-linear video editor"
    LANGUAGES CXX)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# The sources are UTF-8, and MSVC has to be told so.
#
# Every other compiler here assumes it. cl assumes the machine's ANSI code page
# instead, so the em dashes and the middle dots that the panels put on screen --
# "EQ - off", "1920 x 1080", "-inf" -- come out of a narrow literal as two
# mojibake characters rather than one, and every file carrying one draws a
# C4819. Set globally rather than through zaro::warnings: what a byte in a
# string literal means is not a warning policy, and it has to be the same answer
# for the third-party code compiled in this tree as for ours.
if(MSVC)
    add_compile_options(/utf-8)
endif()

# Inline in the release build on Windows as everywhere else.
#
# CMake's RelWithDebInfo for cl is /O2 /Ob1, and /Ob1 inlines only what is
# marked inline: a one-line helper in an anonymous namespace stays a call. In a
# per-pixel loop that is several calls a sample. Turning a 1080p frame into 8-bit
# for the encoder cost 60 to 85 ms here against the few that GCC and Clang make
# of it at -O2, and the shipped Windows build is this configuration.
if(MSVC)
    foreach(language C CXX)
        string(REPLACE "/Ob1" "/Ob2" CMAKE_${language}_FLAGS_RELWITHDEBINFO
               "${CMAKE_${language}_FLAGS_RELWITHDEBINFO}")
    endforeach()
endif()

if(NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()

# Where the Linux packages put the libraries they carry: Qt, FFmpeg, SDL and
# everything those pull in, kept apart from the system's own so that installing
# CutReel cannot change what any other program links against.
#
# A literal rather than CMAKE_INSTALL_LIBDIR, and deliberately: this path is
# also written into every executable's RPATH, and the two have to agree. LIBDIR
# is lib, lib64 or lib/x86_64-linux-gnu depending on the distribution and on the
# prefix in force when GNUInstallDirs was included -- which is not the prefix
# CPack packages with. One spelling, decided here, used in both places.
set(ZARO_PRIVATE_LIBDIR "lib/cutreel")
set(ZARO_PRIVATE_RPATH "$ORIGIN/../${ZARO_PRIVATE_LIBDIR}")

option(ZARO_BUILD_TESTS       "Build the test suite"           ON)
option(ZARO_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
option(ZARO_SANITIZE          "Enable ASan+UBSan (Debug only)"  OFF)

include(CompilerWarnings)

# The version, as a header, generated from project(VERSION) above so that the
# number lives in exactly one place. Anything that wants to show it links
# zaro::version and includes <zaro/Version.h>.
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Version.h.in"
    "${CMAKE_BINARY_DIR}/generated/include/zaro/Version.h"
    @ONLY)
add_library(zaro_version INTERFACE)
add_library(zaro::version ALIAS zaro_version)
target_include_directories(zaro_version
    INTERFACE $<BUILD_INTERFACE:${CMAKE_BINARY_DIR}/generated/include>)

# The third-party attribution, as a header, for the same reason the version is
# one: the About box has to say what is in the binary, and the answer has to
# come from the file that is the answer rather than from a second copy of it
# that somebody remembers to update. Anything that wants it links zaro::notices
# and includes <zaro/Notices.h>.
#
# configure_file tracks its own template, but not a file merely read into a
# variable, so THIRD-PARTY.md is listed as a configure dependency by hand.
# Without that line, editing the notice changes nothing until someone happens to
# re-run CMake for an unrelated reason -- which is the failure mode where the
# binary quietly ships last month's attribution.
include(EmbedText)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/THIRD-PARTY.md")
zaro_text_as_chars(ZARO_THIRD_PARTY_CHARS "${CMAKE_CURRENT_SOURCE_DIR}/THIRD-PARTY.md")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Notices.h.in"
    "${CMAKE_BINARY_DIR}/generated/include/zaro/Notices.h"
    @ONLY)

# The licence texts themselves, in <zaro/Licences.h>, for the window that lists
# what CutReel is made of. The same files the packages install under
# share/doc/CutReel/licenses, plus LICENSE, CutReel's own: a person handed only
# the program can read the terms without finding where an installer put them.
# Each file is a configure dependency, as THIRD-PARTY.md is, so an edited text
# is the one compiled in. A file is known by its path under licenses/, so the
# standard texts are "spdx/MIT.txt" and the rest are bare names.
file(GLOB_RECURSE zaro_licence_names CONFIGURE_DEPENDS LIST_DIRECTORIES false
    RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/licenses" "${CMAKE_CURRENT_SOURCE_DIR}/licenses/*")
# Its README is the index of the others, not a licence.
list(FILTER zaro_licence_names EXCLUDE REGEX "(^|/)README\\.md$")
list(SORT zaro_licence_names)
list(APPEND zaro_licence_names "LICENSE")
set(zaro_licence_arrays "")
set(zaro_licence_entries "")
set(zaro_licence_index 0)
foreach(name IN LISTS zaro_licence_names)
    if(name STREQUAL "LICENSE")
        set(file "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
    else()
        set(file "${CMAKE_CURRENT_SOURCE_DIR}/licenses/${name}")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${file}")
    zaro_text_as_chars(chars "${file}")
    string(APPEND zaro_licence_arrays
        "inline constexpr char kLicence${zaro_licence_index}[] = {\n${chars}};\n")
    string(APPEND zaro_licence_entries
        "    LicenceText{\"${name}\", {detail::kLicence${zaro_licence_index}, "
        "sizeof(detail::kLicence${zaro_licence_index})}},\n")
    math(EXPR zaro_licence_index "${zaro_licence_index} + 1")
endforeach()
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/generated/include/zaro/Licences.h"
    CONTENT "// Generated from licenses/ and LICENSE at configure time. Do not edit.
// See the root CMakeLists.txt, and cmake/EmbedText.cmake for why these are
// arrays of chars and not string literals.
#pragma once

#include <array>
#include <string_view>

namespace zaro {

/// One licence text: its path under licenses/ (\"spdx/MIT.txt\", or \"LICENSE\"
/// for CutReel's own), and the file.
struct LicenceText {
    std::string_view file;
    std::string_view text;
};

namespace detail {
${zaro_licence_arrays}}  // namespace detail

/// Every licence text the packages install, and CutReel's own, by file name.
inline constexpr std::array kLicenceTexts{
${zaro_licence_entries}};

}  // namespace zaro
")
add_library(zaro_notices INTERFACE)
add_library(zaro::notices ALIAS zaro_notices)
target_include_directories(zaro_notices
    INTERFACE $<BUILD_INTERFACE:${CMAKE_BINARY_DIR}/generated/include>)

add_subdirectory(core)
add_subdirectory(ui-core)
add_subdirectory(script)
add_subdirectory(platform)
# After platform: the one part of scripting that renders, and so links it.
add_subdirectory(script/render)
add_subdirectory(tools)
add_subdirectory(app)

if(ZARO_BUILD_TESTS)
    include(CTest)
    enable_testing()

    # Catch2 is fetched and built as part of this project rather than found
    # preinstalled, and it is done here rather than in core/tests. Both halves
    # of that were bugs on Windows:
    #
    # * A find_package config file creates *directory-scoped* imported targets.
    #   Found from core/tests, Catch2::Catch2WithMain existed in core/tests and
    #   nowhere else, and the sibling suites failed to configure with "the
    #   target was not found".
    # * Catch2's own build asks for cxx_std_14, so a prebuilt copy -- vcpkg's,
    #   Homebrew's, the distribution's -- has a library compiled without the
    #   C++17 string_view stringifiers, while our C++20 test sources declare
    #   and call them. That link fails on the one assertion that prints a
    #   string_view, with an undefined Catch::StringMaker<string_view>.
    #
    # Both stayed hidden for as long as no machine had a Catch2 to find: macOS
    # and Linux fetched one, which is a real target, global, and built to our
    # standard. Only Windows, where vcpkg supplies one, took the other path.
    # Fetching everywhere means every platform builds the same Catch2 the same
    # way. A machine without network can still point at a local checkout with
    # -DFETCHCONTENT_SOURCE_DIR_CATCH2=<path>.
    include(FetchContent)
    FetchContent_Declare(Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG        v3.15.3
        GIT_SHALLOW    TRUE
    )
    set(CATCH_INSTALL_DOCS OFF CACHE BOOL "" FORCE)
    set(CATCH_INSTALL_EXTRAS OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(Catch2)
    list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
    # Brings in catch_discover_tests, which every suite below registers with.
    include(Catch)

    add_subdirectory(core/tests)
    add_subdirectory(platform/tests)
    add_subdirectory(app/tests)
endif()

# After every target, because it is about what sits beside them in bin/.
include(WindowsRuntimeDeps)

include(Packaging)

message(STATUS "")
message(STATUS "CutReel ${PROJECT_VERSION}")
message(STATUS "  build type ......... ${CMAKE_BUILD_TYPE}")
message(STATUS "  tests .............. ${ZARO_BUILD_TESTS}")
message(STATUS "  warnings as errors . ${ZARO_WARNINGS_AS_ERRORS}")
message(STATUS "  sanitizers ......... ${ZARO_SANITIZE}")
message(STATUS "")
