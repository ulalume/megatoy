cmake_minimum_required(VERSION 3.24)

set(MEGATOY_VERSION "0.10.2")
project(megatoy VERSION ${MEGATOY_VERSION})

# Objective-C sources are used for macOS integrations
if(APPLE)
  enable_language(OBJC OBJCXX)
endif()

# Project information
set(MEGATOY_VERSION_TAG "v${PROJECT_VERSION}")

# GitHub repository information
set(MEGATOY_GITHUB_USER "ulalume" CACHE STRING "GitHub username")
set(MEGATOY_GITHUB_REPO "megatoy" CACHE STRING "GitHub repository name")

configure_file(
  "${CMAKE_SOURCE_DIR}/src/project_info.hpp.in"
  "${CMAKE_BINARY_DIR}/project_info.hpp"
  @ONLY
)

enable_testing()

option(MEGATOY_SANITIZE "Enable address and undefined behavior sanitizers" OFF)
option(MEGATOY_COVERAGE "Enable Clang source-based coverage" OFF)
if(MEGATOY_SANITIZE AND NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  message(FATAL_ERROR "MEGATOY_SANITIZE requires GCC or Clang")
endif()
if(MEGATOY_COVERAGE AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  message(FATAL_ERROR "MEGATOY_COVERAGE requires Clang")
endif()

# Set Release as the default build type
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Compiler-specific optimization settings
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  message(STATUS "Setting up Release build optimizations")
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    set(OPTIMIZATION_FLAGS
        "-O3"
        "-DNDEBUG"
        "-funroll-loops"
        "-flto"
        "-fomit-frame-pointer"
    )
    string(JOIN " " OPTIMIZATION_STRING ${OPTIMIZATION_FLAGS})
    set(CMAKE_C_FLAGS_RELEASE "${OPTIMIZATION_STRING}")
    set(CMAKE_CXX_FLAGS_RELEASE "${OPTIMIZATION_STRING}")
    set(CMAKE_EXE_LINKER_FLAGS_RELEASE "-flto")
  elseif(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    set(CMAKE_CXX_FLAGS_RELEASE "/O2 /DNDEBUG /GL")
    set(CMAKE_EXE_LINKER_FLAGS_RELEASE "/LTCG")
  endif()
  message(STATUS "Release CXX flags: ${CMAKE_CXX_FLAGS_RELEASE}")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Define M_PI for Windows builds
if(WIN32)
  add_compile_definitions(_USE_MATH_DEFINES)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
  add_compile_options("-fwasm-exceptions" "-sWASM_LEGACY_EXCEPTIONS=0")
endif()

include(cmake/deps.cmake)
include(cmake/embed_assets.cmake)

if(CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
  set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -msimd128")
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -msimd128")
  option(MEGATOY_GENERATE_SIMPLE_HTML
         "Copy a minimal HTML launcher (megatoy_simple.html) alongside megatoy.html"
         ON)
  # Ensure libc++ headers are searched before any sysroot includes injected by dependencies.
  foreach(_inc_dir ${CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES})
    if(_inc_dir MATCHES "/include/c\\+\\+/v1$")
      include_directories(BEFORE SYSTEM "${_inc_dir}")
      break()
    endif()
  endforeach()
endif()

include(cmake/targets.cmake)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
  include(cmake/tests.cmake)
endif()

get_property(MEGATOY_TARGETS DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(target IN LISTS MEGATOY_TARGETS)
  get_target_property(target_type ${target} TYPE)
  if(target_type STREQUAL "EXECUTABLE" OR
     target STREQUAL "megatoy_core" OR target STREQUAL "megatoy_logic")
    if(MEGATOY_SANITIZE)
      target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
      target_link_options(${target} PRIVATE -fsanitize=address,undefined)
    endif()
    if(MEGATOY_COVERAGE)
      target_compile_options(${target} PRIVATE -fprofile-instr-generate -fcoverage-mapping)
      target_link_options(${target} PRIVATE -fprofile-instr-generate -fcoverage-mapping)
    endif()
  endif()
endforeach()

# Copy license bundle during installation so release artifacts automatically
# contain the required notices alongside the binaries.
if(EXISTS "${CMAKE_SOURCE_DIR}/licenses")
  install(DIRECTORY "${CMAKE_SOURCE_DIR}/licenses"
          DESTINATION ".")
endif()
