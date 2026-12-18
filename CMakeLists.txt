cmake_minimum_required(VERSION 3.15)

# Core library of BioMXt: high-performance 2D matrix block-compression.
project(libbiomxt VERSION 1.0.0 LANGUAGES CXX)

# ---------------------------------------------------------------------------
# Compiler Specific Configurations
# ---------------------------------------------------------------------------

if(MSVC)
    # /MP: Enable multi-processor compilation for faster build times.
    # /utf-8: Set source and execution character sets to UTF-8.
    add_compile_options(/MP /utf-8)
endif()

# Enforce C++17 standard compliance across the project.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# Third-party Dependencies (via FetchContent)
# ---------------------------------------------------------------------------

include(FetchContent)

# Set policies to suppress warnings from older CMake versions in dependencies.
set(CMAKE_POLICY_DEFAULT_CMP0000 NEW)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)

# Declare and download the Facebook Zstd library.
# We point to the cmake sub-directory within the zstd repository.
FetchContent_Declare(
  zstd
  GIT_REPOSITORY https://github.com/facebook/zstd.git
  GIT_TAG v1.5.5
  SOURCE_SUBDIR build/cmake
)

# Declare and download zlib for GZIP compression.
set(ZLIB_BUILD_EXAMPLES OFF CACHE BOOL "Build zlib examples" FORCE)
FetchContent_Declare(
  zlib
  GIT_REPOSITORY https://github.com/madler/zlib.git
  GIT_TAG v1.3.1
  GIT_SHALLOW TRUE
)

# Declare and download LZ4 (static library only, no CLI/tests).
# BUILD_SHARED_LIBS is set in this directory scope only so it does not leak
# to the parent project when libbiomxt is consumed via add_subdirectory.
set(BUILD_SHARED_LIBS OFF)
set(BUILD_STATIC_LIBS ON CACHE BOOL "Build static libraries" FORCE)
set(LZ4_BUILD_CLI OFF CACHE BOOL "Build lz4 CLI" FORCE)
FetchContent_Declare(
  lz4
  GIT_REPOSITORY https://github.com/lz4/lz4.git
  GIT_TAG v1.10.0
  GIT_SHALLOW TRUE
  SOURCE_SUBDIR build/cmake
)

FetchContent_MakeAvailable(zstd zlib lz4)

# ---------------------------------------------------------------------------
# Build Output Configuration
# ---------------------------------------------------------------------------

# Redirect library outputs to specific folders within the build directory.
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

# ---------------------------------------------------------------------------
# libbiomxt Target Configuration
# ---------------------------------------------------------------------------

# Recursively collect all source files from the src directory.
file(GLOB_RECURSE LIB_SOURCES CONFIGURE_DEPENDS "src/*.cpp")

# Define 'libbiomxt' as a static library built from the collected sources.
add_library(libbiomxt STATIC ${LIB_SOURCES})
add_library(libbiomxt::libbiomxt ALIAS libbiomxt)

# Configure include directories for the library.
# 'PUBLIC' so that any target linking to libbiomxt inherits these paths.
# '$<BUILD_INTERFACE:...>' keeps absolute paths out of the exported usage
# requirements, preventing hard-coded path issues on other machines.
# Public headers do not expose zstd/zlib/lz4 headers, so third-party include
# directories stay private.
target_include_directories(libbiomxt PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>   # Headers for biomxt
)
target_include_directories(libbiomxt PRIVATE
    $<BUILD_INTERFACE:${zstd_SOURCE_DIR}/lib>                # Headers for zstd dependency
)

# Link compression libraries to libbiomxt. They are implementation details of
# the compression backends, so keep them PRIVATE.
target_link_libraries(libbiomxt PRIVATE libzstd_static zlibstatic lz4_static)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
# Build tests only when this repository is the top-level project, so consumers
# pulling libbiomxt via add_subdirectory/FetchContent do not build them.
set(BIOMXT_IS_TOP_LEVEL OFF)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(BIOMXT_IS_TOP_LEVEL ON)
endif()
option(BIOMXT_BUILD_TESTS "Build libbiomxt test programs" ${BIOMXT_IS_TOP_LEVEL})
if(BIOMXT_BUILD_TESTS)
    enable_testing()
    foreach(test_name test_csv test_conv test_compress test_cache test_true_string)
        add_executable(${test_name} tests/${test_name}.cpp)
        target_link_libraries(${test_name} PRIVATE libbiomxt)
        add_test(NAME ${test_name} COMMAND ${test_name})
    endforeach()
endif()
