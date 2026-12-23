include_guard(GLOBAL)

include(FetchContent)

if(NOT EMSCRIPTEN)
  find_package(OpenGL REQUIRED)
  find_package(CURL REQUIRED)
endif()

# nlohmann_json
FetchContent_Declare(
  nlohmann_json
  GIT_REPOSITORY https://github.com/nlohmann/json
  GIT_TAG        v3.12.0
)
FetchContent_MakeAvailable(nlohmann_json)

if(NOT EMSCRIPTEN)
  # nativefiledialog-extended
  FetchContent_Declare(
    nfd
    GIT_REPOSITORY https://github.com/btzy/nativefiledialog-extended
    GIT_TAG        v1.4.1
    GIT_SUBMODULES ""
  )
  set(NFD_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
  # Only used to give a dialog a parent window, and needs the submodule.
  set(NFD_WAYLAND OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(nfd)
endif()

# SDL3
FetchContent_Declare(
  SDL3
  GIT_REPOSITORY https://github.com/libsdl-org/SDL
  GIT_TAG        release-3.4.22
)
FetchContent_MakeAvailable(SDL3)

# Dear ImGui
FetchContent_Declare(
  imgui
  GIT_REPOSITORY https://github.com/ocornut/imgui
  # The docking feature lives on its own branch; -docking tags are its
  # releases. Pinned rather than tracking the branch so a build is
  # reproducible and an upstream change cannot break CI unannounced.
  GIT_TAG        v1.93.1-docking
)
FetchContent_MakeAvailable(imgui)

# ymfm - YM2612 emulation core.
# ymfm ships no CMake project, so only the sources are fetched; the library
# target is defined in cmake/targets.cmake.
FetchContent_Declare(
  ymfm
  GIT_REPOSITORY https://github.com/aaronsgiles/ymfm
  GIT_TAG        7c14828549bcfc0fde5347aa32518eb25386d68b
)
if(POLICY CMP0169)
  cmake_policy(SET CMP0169 OLD)
endif()
FetchContent_GetProperties(ymfm)
if(NOT ymfm_POPULATED)
  FetchContent_Populate(ymfm)
endif()

# Nuked-OPN2 - YM2612 emulation core.
# Plain C and no CMake project, so only the sources are fetched; the library
# target is defined in cmake/targets.cmake. The repository publishes no tags,
# so the pin below is a commit SHA.
FetchContent_Declare(
  nuked_opn2
  GIT_REPOSITORY https://github.com/nukeykt/Nuked-OPN2
  GIT_TAG        335747d78cb0abbc3b55b004e62dad9763140115
)
FetchContent_GetProperties(nuked_opn2)
if(NOT nuked_opn2_POPULATED)
  FetchContent_Populate(nuked_opn2)
endif()

if(NOT EMSCRIPTEN)
  # RtMidi
  FetchContent_Declare(
    rtmidi
    GIT_REPOSITORY https://github.com/thestk/rtmidi
    GIT_TAG        6.1.0
  )
  set(RTMIDI_BUILD_STATIC_LIBS ON CACHE BOOL "" FORCE)
  set(RTMIDI_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
  set(RTMIDI_BUILD_TESTING OFF CACHE BOOL "" FORCE)
  set(RTMIDI_TARGETNAME_UNINSTALL rtmidi_uninstall CACHE STRING "" FORCE)
  FetchContent_MakeAvailable(rtmidi)
  if(WIN32)
    # The narrow API cuts a device's name to 31 bytes.
    target_compile_definitions(rtmidi PRIVATE UNICODE)
  endif()

  # efsw reports changes made to the workspace's folders outside megatoy.
  # The browser's storage has no outside to change it.
  FetchContent_Declare(
    efsw
    GIT_REPOSITORY https://github.com/SpartanJ/efsw
    GIT_TAG        1.7.5
  )
  # Its options are plain variables here, inside a function so they do not
  # reach the projects added after it.
  function(megatoy_add_efsw)
    set(BUILD_SHARED_LIBS OFF)
    set(BUILD_STATIC_LIBS OFF)
    set(BUILD_TEST_APP OFF)
    set(EFSW_INSTALL OFF)
    FetchContent_MakeAvailable(efsw)
  endfunction()
  megatoy_add_efsw()
endif()

# chord_detector
FetchContent_Declare(
  chord_detector
  GIT_REPOSITORY https://github.com/ulalume/chord_detector
  GIT_TAG        v0.0.2
)
FetchContent_MakeAvailable(chord_detector)

# kissfft
FetchContent_Declare(
  kissfft
  GIT_REPOSITORY https://github.com/mborgerding/kissfft.git
  GIT_TAG        131.2.0
)
set(KISSFFT_STATIC ON CACHE BOOL "" FORCE)
set(KISSFFT_SHARED OFF CACHE BOOL "" FORCE)
set(KISSFFT_PKGCONFIG OFF CACHE BOOL "" FORCE)
set(KISSFFT_TEST     OFF CACHE BOOL "" FORCE)
set(KISSFFT_TOOLS    OFF CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(kissfft)

# ym2612_format - patch file readers and writers.
# It vendors miniz (third_party/miniz amalgamation) as a `miniz` target, which
# megatoy uses directly for .ginpkg packaging.
FetchContent_Declare(
  ym2612_format
  GIT_REPOSITORY https://github.com/ulalume/ym2612_format
  GIT_TAG        v0.5.0
)
set(YM2612_FORMAT_BUILD_CLI OFF CACHE BOOL "" FORCE)
set(YM2612_FORMAT_BUILD_TESTS OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(ym2612_format)

# ym2612_eg - sample-accurate envelope generator simulator, header-only.
# Drives the envelope graph; it is a visualisation model, not an audio path.
FetchContent_Declare(
  ym2612_eg
  GIT_REPOSITORY https://github.com/ulalume/ym2612_eg.git
  GIT_TAG        v0.11.0
)
set(YM2612_EG_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(YM2612_EG_BUILD_BENCH OFF CACHE BOOL "" FORCE)
set(YM2612_EG_BUILD_GOLDEN_GEN OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(ym2612_eg)

# ym2612-patches - the built-in CC0 preset library. Data only (LICENSE,
# .gitignore, vocabulary.json, *.dmp files, their metadata in .ym2612/
# folders); it ships no CMakeLists.txt, so FetchContent_MakeAvailable just
# populates ym2612_patches_SOURCE_DIR instead of add_subdirectory()-ing it.
# The repo publishes no tags, so the pin below is a commit SHA -- bumping
# that SHA is the entire follow-upstream procedure. For offline/local
# development, override with FETCHCONTENT_SOURCE_DIR_YM2612_PATCHES
# (dev-only, never committed; same policy as the other dependency
# overrides).
FetchContent_Declare(
  ym2612_patches
  GIT_REPOSITORY https://github.com/ulalume/ym2612-patches.git
  GIT_TAG        bf0a750b9c67b04cfe8815cec2503d17b5b5abaa
)
FetchContent_MakeAvailable(ym2612_patches)

if(NOT EMSCRIPTEN)
  # doctest, for the tests only
  FetchContent_Declare(
    doctest
    GIT_REPOSITORY https://github.com/doctest/doctest
    GIT_TAG        v2.5.3
  )
  set(DOCTEST_WITH_MAIN_IN_STATIC_LIB OFF CACHE BOOL "" FORCE)
  set(DOCTEST_NO_INSTALL ON CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(doctest)
endif()
