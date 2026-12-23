include(FetchContent)

# The app is one file, without shared libraries beside it.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

# Adds the project of a GitHub repository, or only fetches one without CMake,
# and sets <name>_SOURCE_DIR.
macro(megatoy_fetch name repository tag)
  FetchContent_Declare(${name}
    GIT_REPOSITORY https://github.com/${repository}
    GIT_TAG ${tag})
  FetchContent_MakeAvailable(${name})
endmacro()

megatoy_fetch(nlohmann_json nlohmann/json v3.12.0)
megatoy_fetch(SDL3 libsdl-org/SDL release-3.4.22)
megatoy_fetch(imgui ocornut/imgui v1.93.1-docking)
megatoy_fetch(chord_detector ulalume/chord_detector v0.0.2)

# YM2612 emulation cores, whose targets are in targets.cmake.
megatoy_fetch(ymfm aaronsgiles/ymfm 7c14828549bcfc0fde5347aa32518eb25386d68b)
megatoy_fetch(nuked_opn2 nukeykt/Nuked-OPN2
  335747d78cb0abbc3b55b004e62dad9763140115)

set(KISSFFT_STATIC ON CACHE BOOL "" FORCE)
set(KISSFFT_SHARED OFF CACHE BOOL "" FORCE)
set(KISSFFT_PKGCONFIG OFF CACHE BOOL "" FORCE)
set(KISSFFT_TEST OFF CACHE BOOL "" FORCE)
set(KISSFFT_TOOLS OFF CACHE BOOL "" FORCE)
megatoy_fetch(kissfft mborgerding/kissfft 131.2.0)

# Also has the miniz that .ginpkg files are packed with.
set(YM2612_FORMAT_BUILD_CLI OFF CACHE BOOL "" FORCE)
set(YM2612_FORMAT_BUILD_TESTS OFF CACHE BOOL "" FORCE)
megatoy_fetch(ym2612_format ulalume/ym2612_format v0.5.0)

set(YM2612_EG_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(YM2612_EG_BUILD_BENCH OFF CACHE BOOL "" FORCE)
set(YM2612_EG_BUILD_GOLDEN_GEN OFF CACHE BOOL "" FORCE)
megatoy_fetch(ym2612_eg ulalume/ym2612_eg v0.11.0)

# The built-in presets.
megatoy_fetch(ym2612_patches ulalume/ym2612-patches
  bf0a750b9c67b04cfe8815cec2503d17b5b5abaa)

if(EMSCRIPTEN)
  return()
endif()

find_package(OpenGL REQUIRED)
find_package(CURL REQUIRED)

# Its submodule only gives a dialog on Wayland a parent window.
set(NFD_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(NFD_WAYLAND OFF CACHE BOOL "" FORCE)
FetchContent_Declare(nfd
  GIT_REPOSITORY https://github.com/btzy/nativefiledialog-extended
  GIT_TAG v1.4.1
  GIT_SUBMODULES "")
FetchContent_MakeAvailable(nfd)

set(RTMIDI_BUILD_STATIC_LIBS ON CACHE BOOL "" FORCE)
set(RTMIDI_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(RTMIDI_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(RTMIDI_TARGETNAME_UNINSTALL rtmidi_uninstall CACHE STRING "" FORCE)
megatoy_fetch(rtmidi thestk/rtmidi 6.1.0)
if(WIN32)
  # The narrow API cuts a device's name to 31 bytes.
  target_compile_definitions(rtmidi PRIVATE UNICODE)
endif()

# In a function, as the names of its options are not its own.
function(megatoy_add_efsw)
  set(BUILD_SHARED_LIBS OFF)
  set(BUILD_STATIC_LIBS OFF)
  set(BUILD_TEST_APP OFF)
  set(EFSW_INSTALL OFF)
  megatoy_fetch(efsw SpartanJ/efsw 1.7.5)
endfunction()
megatoy_add_efsw()

set(DOCTEST_WITH_MAIN_IN_STATIC_LIB OFF CACHE BOOL "" FORCE)
set(DOCTEST_NO_INSTALL ON CACHE BOOL "" FORCE)
megatoy_fetch(doctest doctest/doctest v2.5.3)
