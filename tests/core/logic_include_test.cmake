# Each directory below src/gui, then those it may include. None of them may
# include src/gui or ImGui, and only src/app is above the others. One listed
# inside another follows its own line alone.

cmake_minimum_required(VERSION 3.24)

set(layers
  "app: audio core formats patches platform preferences system update workspace ym2612"
  "audio: platform ym2612"
  "core:"
  "formats: core ym2612"
  "midi: audio core ym2612"
  "patches: audio core formats platform preferences system workspace ym2612"
  "platform: audio core midi ym2612"
  "platform/web: audio core formats midi patches platform system workspace ym2612"
  "preferences: core platform system workspace ym2612"
  "system: core platform workspace"
  "update: platform"
  "workspace: core"
  "ym2612: audio core")

set(offenders "")
foreach(layer IN LISTS layers)
  string(REGEX MATCHALL "[a-z0-9/]+" allowed "${layer}")
  list(GET allowed 0 directory)
  file(GLOB_RECURSE sources "${MEGATOY_SOURCE_DIR}/src/${directory}/*")
  if(directory STREQUAL "platform")
    list(FILTER sources EXCLUDE REGEX "/src/platform/web/")
  endif()
  foreach(source IN LISTS sources)
    file(READ "${source}" text)
    string(REGEX MATCHALL "#[ \t]*include[ \t]*[<\"][^>\"\n]+" includes
                          "${text}")
    foreach(include IN LISTS includes)
      string(REGEX REPLACE "^[^<\"]+[<\"](\\.\\./)*" "" include "${include}")
      string(REGEX REPLACE "/.*" "" from "${include}")
      if(include MATCHES "imgui"
         OR (IS_DIRECTORY "${MEGATOY_SOURCE_DIR}/src/${from}"
             AND NOT from IN_LIST allowed))
        file(RELATIVE_PATH relative "${MEGATOY_SOURCE_DIR}" "${source}")
        list(APPEND offenders "${relative}: ${include}")
      endif()
    endforeach()
  endforeach()
endforeach()

if(offenders)
  string(REPLACE ";" "\n  " listing "${offenders}")
  message(FATAL_ERROR "Includes of a directory above:\n  ${listing}")
endif()
