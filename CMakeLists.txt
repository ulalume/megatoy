cmake_minimum_required(VERSION 3.24)
project(megatoy VERSION 0.10.3)
if(APPLE)
  enable_language(OBJC OBJCXX)
endif()

option(MEGATOY_SANITIZE "Enable address and undefined behavior sanitizers" OFF)
option(MEGATOY_COVERAGE "Enable Clang source-based coverage" OFF)
set(MEGATOY_GITHUB_USER "ulalume" CACHE STRING "GitHub username")
set(MEGATOY_GITHUB_REPO "megatoy" CACHE STRING "GitHub repository name")
configure_file(src/project_info.hpp.in project_info.hpp @ONLY)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
# Without -ffast-math: the envelope curves use infinity for a phase that never
# advances.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  set(CMAKE_C_FLAGS_RELEASE
      "-O3 -DNDEBUG -funroll-loops -flto -fomit-frame-pointer")
  set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_C_FLAGS_RELEASE}")
  set(CMAKE_EXE_LINKER_FLAGS_RELEASE "-flto")
elseif(MSVC)
  set(CMAKE_CXX_FLAGS_RELEASE "/O2 /DNDEBUG /GL")
  set(CMAKE_EXE_LINKER_FLAGS_RELEASE "/LTCG")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
file(CREATE_LINK ${CMAKE_BINARY_DIR}/compile_commands.json
     ${CMAKE_SOURCE_DIR}/compile_commands.json
     RESULT ignored COPY_ON_ERROR SYMBOLIC)

if(EMSCRIPTEN)
  add_compile_options(-fwasm-exceptions -sWASM_LEGACY_EXCEPTIONS=0)
  add_link_options(-fwasm-exceptions -sWASM_LEGACY_EXCEPTIONS=0)
endif()

include(cmake/deps.cmake)

if(EMSCRIPTEN)
  add_compile_options(-msimd128)
elseif(MSVC)
  add_compile_options(/utf-8)
endif()

# Of what is installed, `cmake --install <build> --component megatoy` puts out
# the app alone, without the libraries' files.
set(CMAKE_INSTALL_DEFAULT_COMPONENT_NAME megatoy)
include(cmake/targets.cmake)

if(NOT EMSCRIPTEN)
  enable_testing()
  include(cmake/tests.cmake)
endif()
