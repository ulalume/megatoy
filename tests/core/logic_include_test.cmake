# Each directory below src/gui, then those it may include, which all come
# before it here. None of them may include src/gui or ImGui, and only src/app
# is above the others.

cmake_minimum_required(VERSION 3.24)

set(layers
  "core:"
  "ym2612: core"
  "platform: core"
  "workspace: core platform"
  "formats: core platform ym2612"
  "audio: platform ym2612"
  "midi: audio core platform ym2612"
  "preferences: core platform workspace ym2612"
  "patches: core formats platform preferences workspace ym2612"
  "update:"
  "web: core formats patches platform"
  "app: audio core formats patches platform preferences update web workspace ym2612")

set(offenders "")
foreach(layer IN LISTS layers)
  string(REGEX MATCHALL "[a-z0-9/]+" allowed "${layer}")
  list(GET allowed 0 directory)
  file(GLOB_RECURSE sources "${MEGATOY_SOURCE_DIR}/src/${directory}/*")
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
