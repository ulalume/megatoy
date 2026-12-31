# All that is served, in <build>/web_dist.
set(MEGATOY_WEB_DIST ${CMAKE_BINARY_DIR}/web_dist)
configure_file(dist/web_shell_simple.html ${MEGATOY_WEB_DIST}/index.html COPYONLY)
configure_file(dist/icon.ico ${MEGATOY_WEB_DIST}/icon.ico COPYONLY)
configure_file(dist/web_audio_worklet.js
  ${MEGATOY_WEB_DIST}/megatoy-audio-worklet.js COPYONLY)
install(DIRECTORY ${MEGATOY_WEB_DIST}/ DESTINATION .)

set(MEGATOY_PRE_JS
  ${CMAKE_SOURCE_DIR}/dist/web_pre.js ${CMAKE_SOURCE_DIR}/dist/web_audio_pre.js)
set_target_properties(megatoy PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY ${MEGATOY_WEB_DIST}
  LINK_DEPENDS "${MEGATOY_PRE_JS}")
list(TRANSFORM MEGATOY_PRE_JS PREPEND "SHELL:--pre-js ")
target_link_options(megatoy PRIVATE
  ${MEGATOY_PRE_JS}
  -sFORCE_FILESYSTEM=1
  -lidbfs.js
  -sFULL_ES3=1
  -sMAX_WEBGL_VERSION=2
  -sMIN_WEBGL_VERSION=2
  -sINITIAL_MEMORY=134217728
  -sALLOW_MEMORY_GROWTH=1
  -sMAXIMUM_MEMORY=1073741824
  # main() has AppServices on its stack.
  -sSTACK_SIZE=1048576
  # Where PathService looks for them.
  "SHELL:--preload-file ${ym2612_patches_SOURCE_DIR}@/app/assets/presets"
  "SHELL:--exclude-file */.git")

# The engine as the browser's audio thread runs it: a module without
# Emscripten's JavaScript, which dist/web_audio_worklet.js instantiates.
add_executable(megatoy_audio
  src/audio/audio_engine.cpp
  src/audio/channel_allocator.cpp
  src/audio/scope_buffer.cpp
  src/audio/worklet_engine.cpp
  src/ym2612/channel.cpp
  src/ym2612/device.cpp
  src/ym2612/nuked_chip.cpp
  src/ym2612/resampler.cpp
  src/ym2612/ymfm_chip.cpp)
set_target_properties(megatoy_audio PROPERTIES
  OUTPUT_NAME megatoy-audio
  SUFFIX .wasm
  RUNTIME_OUTPUT_DIRECTORY ${MEGATOY_WEB_DIST})
target_include_directories(megatoy_audio PRIVATE src)
target_link_libraries(megatoy_audio PRIVATE
  ymfm_core nuked_opn2_core nlohmann_json::nlohmann_json ym2612_format)
target_link_options(megatoy_audio PRIVATE
  -sSTANDALONE_WASM
  --no-entry
  -sINITIAL_MEMORY=16777216
  -sALLOW_MEMORY_GROWTH=0
  -sSTACK_SIZE=262144)
add_dependencies(megatoy megatoy_audio)
