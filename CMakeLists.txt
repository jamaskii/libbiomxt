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
target_include_directories(libbiomxt PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>   # Headers for biomxt
    $<BUILD_INTERFACE:${zstd_SOURCE_DIR}/lib>                # Headers for zstd dependency
)

# Link compression libraries to libbiomxt.
# Using 'PUBLIC' indicates a transitive dependency: because libbiomxt's
# public headers depend on zstd types, any project linking to libbiomxt
# must also be automatically linked against libzstd_static. zlib and lz4 are
# internal implementation details of the compression backends.
target_link_libraries(libbiomxt PUBLIC libzstd_static)
target_link_libraries(libbiomxt PRIVATE zlibstatic lz4_static)
