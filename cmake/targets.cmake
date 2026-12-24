include(cmake/embed_assets.cmake)

add_library(imgui_lib
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_demo.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
  ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp)
target_include_directories(imgui_lib PUBLIC
  ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_link_libraries(imgui_lib PUBLIC SDL3::SDL3)
if(EMSCRIPTEN)
  target_compile_definitions(imgui_lib PUBLIC
    IMGUI_IMPL_OPENGL_ES3 IMGUI_IMPL_OPENGL_LOADER_CUSTOM)
  # Before 6.0.4, Emscripten crashes compiling ImGui::NewFrame with SIMD.
  target_compile_options(imgui_lib PRIVATE -mno-simd128)
else()
  target_link_libraries(imgui_lib PUBLIC OpenGL::GL)
endif()

# The OPN family shares its ADPCM and SSG engines.
add_library(ymfm_core STATIC
  ${ymfm_SOURCE_DIR}/src/ymfm_opn.cpp
  ${ymfm_SOURCE_DIR}/src/ymfm_adpcm.cpp
  ${ymfm_SOURCE_DIR}/src/ymfm_ssg.cpp)
target_include_directories(ymfm_core PUBLIC ${ymfm_SOURCE_DIR}/src)

add_library(nuked_opn2_core STATIC ${nuked_opn2_SOURCE_DIR}/ym3438.c)
target_include_directories(nuked_opn2_core PUBLIC ${nuked_opn2_SOURCE_DIR})

# All but the GUI, the layers from the bottom up.
add_library(megatoy_logic STATIC
  src/core/files.cpp
  src/core/status.cpp
  src/core/utc_time.cpp
  src/core/utf8_utils.cpp
  src/ym2612/channel.cpp
  src/ym2612/device.cpp
  src/ym2612/envelope_curve.cpp
  src/ym2612/nuked_chip.cpp
  src/ym2612/operator_edit.cpp
  src/ym2612/operator_text.cpp
  src/ym2612/resampler.cpp
  src/ym2612/ymfm_chip.cpp
  src/platform/clipboard.cpp
  src/platform/file_manager.cpp
  src/platform/file_system.cpp
  src/platform/open_url.cpp
  src/platform/path_service.cpp
  src/workspace/workspace.cpp
  src/formats/ginpkg.cpp
  src/formats/patch_io.cpp
  src/formats/patch_url.cpp
  src/formats/ym2612_format_adapter.cpp
  src/audio/audio_engine.cpp
  src/audio/channel_allocator.cpp
  src/audio/scope_buffer.cpp
  src/audio/scope_trigger.cpp
  src/audio/spectrum_analyzer.cpp
  src/preferences/preference_manager.cpp
  src/preferences/preference_storage_json.cpp
  src/preferences/theme.cpp
  src/patches/document_disk_versions.cpp
  src/patches/filename_utils.cpp
  src/patches/filesystem_patch_storage.cpp
  src/patches/folder_watcher.cpp
  src/patches/import_pipeline.cpp
  src/patches/instrument_icons.cpp
  src/patches/patch_entry_actions.cpp
  src/patches/patch_files.cpp
  src/patches/patch_filter.cpp
  src/patches/patch_lab.cpp
  src/patches/patch_lab_sources.cpp
  src/patches/patch_metadata.cpp
  src/patches/patch_repository.cpp
  src/patches/patch_session.cpp
  src/patches/patch_session_documents.cpp
  src/patches/patch_session_entries.cpp
  src/patches/relocation.cpp
  src/patches/patch_session_files.cpp
  src/patches/patch_session_workspace.cpp
  src/patches/patch_tree_flatten.cpp
  src/patches/patch_tree_navigation.cpp
  src/patches/patch_tweak.cpp
  src/patches/patch_write.cpp
  src/patches/persistent_parse_cache.cpp
  src/patches/save_as_dialog.cpp
  src/patches/save_controls.cpp
  src/update/changelog.cpp
  src/update/changelog_gate.cpp
  src/update/version.cpp
  src/app/document_actions.cpp
  src/app/drop_actions.cpp
  src/app/file_prompts.cpp
  src/app/frame.cpp
  src/app/history.cpp
  src/app/library_actions.cpp
  src/app/library_undo.cpp
  src/app/operator_commands.cpp
  src/app/operator_selection.cpp
  src/app/patch_player.cpp
  src/app/save_actions.cpp
  src/app/services.cpp)
target_include_directories(megatoy_logic PUBLIC src ${CMAKE_BINARY_DIR})
target_link_libraries(megatoy_logic PUBLIC
  ymfm_core
  nuked_opn2_core
  SDL3::SDL3
  nlohmann_json::nlohmann_json
  chord_detector::chord_detector
  kissfft
  miniz
  ym2612_format
  ym2612_eg::ym2612_eg)

add_library(megatoy_core
  src/gui/areas.cpp
  src/gui/fonts/system_font.cpp
  src/gui/gui_manager.cpp
  src/gui/layouts.cpp
  src/gui/os_file_drop.cpp
  src/gui/patch_save_dialog.cpp
  src/gui/save_export_popups.cpp
  src/gui/tab_bar_lines.cpp
  src/gui/ui_renderer.cpp
  src/gui/ui_scale.cpp
  src/gui/window_chrome.cpp
  src/gui/components/about_dialog.cpp
  src/gui/components/changelog_dialog.cpp
  src/gui/components/confirmation_dialog.cpp
  src/gui/components/custom_keys_editor.cpp
  src/gui/components/envelope_image.cpp
  src/gui/components/footer_bar.cpp
  src/gui/components/instrument_icon_picker.cpp
  src/gui/components/main_menu.cpp
  src/gui/components/midi_keyboard.cpp
  src/gui/components/modal.cpp
  src/gui/components/operator_commands.cpp
  src/gui/components/operator_editor.cpp
  src/gui/components/patch_drop.cpp
  src/gui/components/patch_editor.cpp
  src/gui/components/patch_editor_header.cpp
  src/gui/components/patch_editor_tabs.cpp
  src/gui/components/patch_editor_tools.cpp
  src/gui/components/patch_lab_window.cpp
  src/gui/components/patch_selector.cpp
  src/gui/components/patch_selector_shared.cpp
  src/gui/components/patch_tree_view.cpp
  src/gui/components/preferences.cpp
  src/gui/components/preview/algorithm_preview.cpp
  src/gui/components/preview/ssg_preview.cpp
  src/gui/components/star_rating.cpp
  src/gui/components/status_toasts.cpp
  src/gui/components/view_patch_drop.cpp
  src/gui/components/waveform.cpp
  src/gui/image/picture.cpp
  src/gui/image/texture_utils.cpp
  src/gui/input/document_shortcuts.cpp
  src/gui/input/history_shortcuts.cpp
  src/gui/input/keyboard_typing.cpp
  src/gui/input/touch.cpp
  src/gui/styles/megatoy_style.cpp
  src/gui/styles/theme.cpp)
target_link_libraries(megatoy_core PUBLIC megatoy_logic imgui_lib)

if(EMSCRIPTEN)
  target_sources(megatoy_logic PRIVATE
    src/platform/trash.cpp
    src/platform/web/clipboard.cpp
    src/platform/web/host.cpp
    src/platform/web/keyboard_layout.cpp
    src/platform/web/local_storage.cpp
    src/platform/web/storage.cpp
    src/platform/web/system_text.cpp
    src/workspace/stored_folders.cpp
    src/audio/web_audio_worklet.cpp
    src/midi/web_midi_backend.cpp
    src/web/download.cpp
    src/web/files.cpp
    src/web/folder_import.cpp)
  target_sources(megatoy_core PRIVATE
    src/gui/web_folder_import_dialog.cpp
    src/gui/web_layout_storage.cpp
    src/gui/web_storage_flush_dialog.cpp)
else()
  target_sources(megatoy_logic PRIVATE
    src/platform/file_dialog.cpp
    src/platform/native/host.cpp
    src/audio/audio_manager.cpp
    src/midi/rtmidi_backend.cpp
    src/patches/background_folder_scan.cpp
    src/update/update_checker.cpp)
  target_sources(megatoy_core PRIVATE
    src/gui/components/folder_scan_dialog.cpp)
  target_link_libraries(megatoy_logic PUBLIC CURL::libcurl nfd rtmidi efsw)
endif()

if(APPLE)
  target_sources(megatoy_logic PRIVATE
    src/platform/file_dialog_mac.mm
    src/platform/system_text_mac.cpp
    src/platform/trash_mac.mm
    src/audio/core_audio_transport.cpp)
  target_sources(megatoy_core PRIVATE
    src/gui/native_menu_mac.mm
    src/gui/window_chrome_mac.mm)
  target_compile_options(megatoy_logic PUBLIC
    $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
  target_compile_definitions(megatoy_core PUBLIC GL_SILENCE_DEPRECATION)
  target_link_libraries(megatoy_logic PUBLIC
    "-framework AppKit"
    "-framework AudioToolbox"
    "-framework CoreAudio"
    "-framework CoreFoundation"
    "-framework CoreGraphics"
    "-framework CoreText"
    "-framework Foundation"
    "-framework UniformTypeIdentifiers")
elseif(WIN32)
  target_sources(megatoy_logic PRIVATE
    src/platform/system_text_windows.cpp
    src/platform/trash_windows.cpp
    src/audio/sdl_audio_transport.cpp)
  target_sources(megatoy_core PRIVATE
    src/gui/native_menu.cpp
    src/gui/window_chrome_windows.cpp)
  # Every executable gets it: path::string() and paths made of a std::string
  # are UTF-8 with it, from Windows 10 1903 on.
  target_sources(megatoy_logic INTERFACE
    ${CMAKE_SOURCE_DIR}/cmake/windows_utf8.manifest)
  target_link_libraries(megatoy_logic PUBLIC
    dwrite normaliz ole32 shell32 uuid)
  target_link_libraries(megatoy_core PUBLIC comctl32)
else()
  target_sources(megatoy_core PRIVATE
    src/gui/native_menu.cpp
    src/gui/window_chrome_sdl.cpp)
  if(NOT EMSCRIPTEN)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(PANGOCAIRO REQUIRED IMPORTED_TARGET pangocairo)
    target_sources(megatoy_logic PRIVATE
      src/platform/system_text_linux.cpp
      src/platform/trash_linux.cpp
      src/audio/sdl_audio_transport.cpp)
    target_link_libraries(megatoy_logic PUBLIC PkgConfig::PANGOCAIRO)
  endif()
endif()

# For all that links megatoy_logic: megatoy_core, the app and the tests.
if(MEGATOY_SANITIZE)
  set(MEGATOY_INSTRUMENTATION
    -fsanitize=address,undefined -fno-omit-frame-pointer)
elseif(MEGATOY_COVERAGE)
  set(MEGATOY_INSTRUMENTATION -fprofile-instr-generate -fcoverage-mapping)
endif()
target_compile_options(megatoy_logic PUBLIC ${MEGATOY_INSTRUMENTATION})
target_link_options(megatoy_logic PUBLIC ${MEGATOY_INSTRUMENTATION})

file(GLOB MEGATOY_EMBEDDED_FILES CONFIGURE_DEPENDS
  RELATIVE ${CMAKE_SOURCE_DIR}
  assets/fonts/*.otf assets/images/*.png licenses/*.txt)
megatoy_embed_files(${CMAKE_BINARY_DIR}/embedded_assets_registry.hpp
  "${MEGATOY_EMBEDDED_FILES}")

add_executable(megatoy MACOSX_BUNDLE WIN32 src/main.cpp)
target_link_libraries(megatoy PRIVATE megatoy_core)
install(DIRECTORY licenses DESTINATION .)

if(EMSCRIPTEN)
  include(cmake/web.cmake)
  return()
endif()

install(TARGETS megatoy BUNDLE DESTINATION . RUNTIME DESTINATION .)

set(MEGATOY_PRESETS_DESTINATION $<TARGET_FILE_DIR:megatoy>/presets)
if(APPLE)
  set(MEGATOY_PRESETS_DESTINATION
    $<TARGET_BUNDLE_CONTENT_DIR:megatoy>/Resources/presets)
else()
  install(DIRECTORY ${ym2612_patches_SOURCE_DIR}/ DESTINATION presets
    PATTERN .git EXCLUDE)
endif()
add_custom_command(TARGET megatoy POST_BUILD
  COMMAND ${CMAKE_COMMAND} -DSOURCE=${ym2612_patches_SOURCE_DIR}
          -DDESTINATION=${MEGATOY_PRESETS_DESTINATION}
          -P ${CMAKE_SOURCE_DIR}/cmake/copy_presets.cmake)

if(APPLE)
  target_sources(megatoy PRIVATE dist/icon.icns)
  set_source_files_properties(dist/icon.icns
    PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  # AppKit shows no open or save panel for a bundle without an identifier.
  set_target_properties(megatoy PROPERTIES
    MACOSX_BUNDLE_ICON_FILE icon.icns
    MACOSX_BUNDLE_BUNDLE_NAME megatoy
    MACOSX_BUNDLE_GUI_IDENTIFIER io.github.${MEGATOY_GITHUB_USER}.megatoy
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
    MACOSX_BUNDLE_LONG_VERSION_STRING ${PROJECT_VERSION}
    MACOSX_BUNDLE_INFO_STRING "megatoy ${PROJECT_VERSION}"
    MACOSX_BUNDLE_COPYRIGHT "MIT License")
  # The linker signs only the executable; a bundle is valid once its resources
  # are signed too.
  install(CODE [[
    execute_process(
      COMMAND codesign --force --sign -
              "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/megatoy.app"
      COMMAND_ERROR_IS_FATAL ANY)]])
elseif(WIN32)
  configure_file(cmake/windows_icon.rc.in megatoy_icon.rc @ONLY)
  target_sources(megatoy PRIVATE ${CMAKE_BINARY_DIR}/megatoy_icon.rc)
else()
  configure_file(dist/icon.png icon.png COPYONLY)
  install(FILES dist/icon.png DESTINATION .)
endif()
