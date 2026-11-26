cmake_minimum_required(VERSION 3.20)

# Windows: dependencies come from vcpkg (vcpkg.json), statically linked, through the
# toolchain under VCPKG_ROOT. Linux: from the system's packages.
if(WIN32 AND NOT DEFINED VCPKG_TARGET_TRIPLET)
  set(VCPKG_TARGET_TRIPLET "x64-windows-static" CACHE STRING "Vcpkg target triplet")
endif()

if (WIN32 AND NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE FILEPATH "Vcpkg toolchain file")
endif()

if (NOT DEFINED CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type")
endif()

project(FViewV5 VERSION 5.0.0 LANGUAGES CXX)

# The major version is the generation: FView V5 is 5.x for as long as this code base lives.
# A published release is built with this ON, and then reads just "5.0.0"; every other build
# reads "5.0.0 dev-<n> <commit> <time>" (cmake/MakeBuildInfo.cmake).
option(FVIEW_OFFICIAL_BUILD "A published release: the version is just the number" OFF)

# Set C++20 standard
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Set compiler flags for Clang
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Wextra -Wpedantic")
    set(CMAKE_CXX_FLAGS_DEBUG "-g -O0")
    set(CMAKE_CXX_FLAGS_RELEASE "-O3 -DNDEBUG")
endif()

# Set compiler flags for MSVC
if(CMAKE_CXX_COMPILER_ID MATCHES "MSVC")
    # /MP: multiprocessor compilation (one cl.exe process per .cpp file).
    # Only for MSBuild generator — Ninja handles file-level parallelism itself.
    if(CMAKE_GENERATOR MATCHES "Visual Studio")
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /W4 /MP")
    else()
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /W4")
    endif()
    set(CMAKE_CXX_FLAGS_DEBUG "/Od /Zi")
    set(CMAKE_CXX_FLAGS_RELEASE "/O2 /DNDEBUG")
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# Build options (Win32 GUI defaults ON only where it can build)
option(BUILD_CLI "Build CLI executable" ON)
option(BUILD_TESTS "Build test suite" ON)
option(BUILD_GUI_WIN32 "Build Win32 GUI executable" OFF)
option(BUILD_GUI_LINUX "Build Linux GUI executable" OFF)

if(WIN32)
    unset(BUILD_GUI_WIN32 CACHE)
    option(BUILD_GUI_WIN32 "Build Win32 GUI executable" ON)
else()
    unset(BUILD_GUI_LINUX CACHE)
    option(BUILD_GUI_LINUX "Build Linux GUI executable" ON)
endif()

# The one Windows application manifest, embedded in EVERY Windows executable -- the GUI,
# the CLI and the tests -- so a broken manifest breaks the tests too. Its UTF-8
# activeCodePage is what makes the backend's UTF-8 std::string paths correct when they
# reach narrow APIs (ifstream, filesystem::path, spdlog's fopen). Listed
# as a source, MSVC's linker merges it with its own (UAC) manifest.
if(WIN32)
    set(FVIEW_WINDOWS_MANIFEST ${CMAKE_SOURCE_DIR}/windows/fview.manifest)
    # The version resources' numbers, from project(VERSION) above -- nowhere else.
    set(FVIEW_GENERATED_DIR ${CMAKE_BINARY_DIR}/generated)
    configure_file(${CMAKE_SOURCE_DIR}/windows/fview_version.h.in
                   ${FVIEW_GENERATED_DIR}/fview_version.h @ONLY)
else()
    set(FVIEW_WINDOWS_MANIFEST)
endif()

# Which SPDLOG_* calls exist at all: a call below this floor is removed by the preprocessor
# and no run-time level can bring it back, while one above it always evaluates its
# arguments even when the run-time level filters it out. Release keeps DEBUG, so a user
# can be asked to turn detailed logging on; TRACE (per window message, per paint, per
# block, and anything with expensive arguments) exists only in the in-house Debug build.
# Undefined, spdlog's default is INFO, which silently removed every debug and trace call
# from both builds.
add_compile_definitions(
    $<IF:$<CONFIG:Debug>,SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_TRACE,SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_DEBUG>)

# Before any subdirectory that adds tests: fviewcli/ registers end-to-end ones.
if(BUILD_TESTS)
    enable_testing()
endif()

# Backend library (always built - required by all)
add_subdirectory(common)

# CLI executable
if(BUILD_CLI)
    add_subdirectory(fviewcli)
endif()

# Win32 GUI executable (future)
if(BUILD_GUI_WIN32)
    add_subdirectory(guiwin32)
endif()

# Linux Qt 6 Widgets GUI executable
if(BUILD_GUI_LINUX)
    add_subdirectory(guilinux)
endif()

# Test executable
if(BUILD_TESTS)
    add_subdirectory(tests)
endif()

# Print configuration summary
message(STATUS "")
message(STATUS "FViewV5 Configuration Summary:")
message(STATUS "  C++ Standard:      C++${CMAKE_CXX_STANDARD}")
message(STATUS "  Compiler:          ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "  Vcpkg Triplet:     ${VCPKG_TARGET_TRIPLET}")
message(STATUS "  Build Type:        ${CMAKE_BUILD_TYPE}")
message(STATUS "  Build CLI:         ${BUILD_CLI}")
message(STATUS "  Build GUI Win32:   ${BUILD_GUI_WIN32}")
message(STATUS "  Build GUI Linux:   ${BUILD_GUI_LINUX}")
message(STATUS "  Build Tests:       ${BUILD_TESTS}")
message(STATUS "")
