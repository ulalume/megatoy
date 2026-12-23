# Writes `header`, which has the bytes of `files` in a map by their paths. The
# files are named from the source directory; the map leaves out "assets/".
function(megatoy_embed_files header files)
  foreach(file IN LISTS files)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${file})
    file(READ ${file} bytes HEX)
    string(REGEX REPLACE "(..)" "0x\\1," bytes "${bytes}")
    string(MAKE_C_IDENTIFIER ${file} name)
    string(REGEX REPLACE "^assets/" "" path ${file})
    string(APPEND arrays "inline const uint8_t ${name}[] = {${bytes}};\n")
    string(APPEND entries "    {\"${path}\", {${name}, sizeof(${name})}},\n")
  endforeach()
  file(CONFIGURE OUTPUT ${header} @ONLY CONTENT "#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>

namespace embedded_assets {
${arrays}
struct ResourceInfo {
  const uint8_t *data;
  size_t size;
};

inline const std::unordered_map<std::string, ResourceInfo> resource_registry = {
${entries}};
}
")
endfunction()
