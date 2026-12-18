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
FetchContent_MakeAvailable(zstd)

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

# Link the internal zstd static library to libbiomxt.
# Using 'PUBLIC' indicates a transitive dependency: because libbiomxt's
# public headers depend on zstd types, any project linking to libbiomxt
# must also be automatically linked against libzstd_static.
target_link_libraries(libbiomxt PUBLIC libzstd_static)
