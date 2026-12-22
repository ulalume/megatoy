file(GLOB_RECURSE MEGATOY_TEST_SOURCES CONFIGURE_DEPENDS
  ${CMAKE_SOURCE_DIR}/tests/*_test.cpp)
set(MEGATOY_GUI_TEST_SOURCES ${MEGATOY_TEST_SOURCES})
list(FILTER MEGATOY_GUI_TEST_SOURCES INCLUDE REGEX "/tests/(app|gui)/")
# On its own: it waits for the system to report changes to files.
set(MEGATOY_FOLDER_WATCHER_TEST_SOURCES
  ${CMAKE_SOURCE_DIR}/tests/patches/folder_watcher_test.cpp)
list(REMOVE_ITEM MEGATOY_TEST_SOURCES
  ${MEGATOY_GUI_TEST_SOURCES} ${MEGATOY_FOLDER_WATCHER_TEST_SOURCES})
if(WIN32)
  list(FILTER MEGATOY_TEST_SOURCES EXCLUDE REGEX "/file_manager_test")
endif()

function(megatoy_add_test name library)
  add_executable(${name} tests/support/main.cpp ${ARGN})
  target_include_directories(${name} PRIVATE tests)
  target_link_libraries(${name} PRIVATE ${library} doctest::doctest)
  target_compile_definitions(${name} PRIVATE
    MEGATOY_TESTS_DIR="${CMAKE_SOURCE_DIR}/tests"
    YM2612_PATCHES_VOCABULARY="${ym2612_patches_SOURCE_DIR}/vocabulary.json")
  add_test(NAME ${name} COMMAND ${name})
endfunction()

megatoy_add_test(megatoy_tests megatoy_logic ${MEGATOY_TEST_SOURCES}
  src/platform/web/web_patch_url.cpp)
# Defines what the libraries have for the system's Trash, dialogs and browser,
# so that those are not linked.
megatoy_add_test(megatoy_gui_tests megatoy_core
  tests/support/fake_desktop.cpp ${MEGATOY_GUI_TEST_SOURCES})
# ImGui as the app links it, but telling the tests what items it makes. An
# executable takes these objects before the ones in imgui_lib.
add_library(megatoy_imgui_items OBJECT
  tests/support/imgui_items.cpp
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp)
target_include_directories(megatoy_imgui_items PUBLIC
  tests ${imgui_SOURCE_DIR})
target_compile_definitions(megatoy_imgui_items PUBLIC IMGUI_ENABLE_TEST_ENGINE)
target_link_libraries(megatoy_gui_tests PRIVATE megatoy_imgui_items)

# Run by tests/tools/drawing/compare.py.
add_executable(ui_drawing EXCLUDE_FROM_ALL
  tests/support/fake_desktop.cpp tests/tools/drawing/ui_drawing.cpp)
target_link_libraries(ui_drawing PRIVATE
  megatoy_core megatoy_imgui_items doctest::doctest)

megatoy_add_test(folder_watcher_test megatoy_logic
  ${MEGATOY_FOLDER_WATCHER_TEST_SOURCES})

foreach(script core/logic_include_test platform/platform_macro_include_test)
  get_filename_component(name ${script} NAME)
  add_test(NAME ${name}
    COMMAND ${CMAKE_COMMAND} -DMEGATOY_SOURCE_DIR=${CMAKE_SOURCE_DIR}
            -P ${CMAKE_SOURCE_DIR}/tests/${script}.cmake)
endforeach()

# Convenience target to build and run tests
add_custom_target(check
  DEPENDS megatoy_tests megatoy_gui_tests folder_watcher_test
  COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure
  WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
