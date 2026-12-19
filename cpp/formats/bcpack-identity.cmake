# The BCPack decoder's builtin bytes (bridge/formats.h vicious_bcpack_builtin):
# the tables it ships with (bcpack-tables.bin) and its own source
# (bcpack.cpp), built into the program as they are on disk. The tables are
# the decoder's; both together are what decides its output, which the
# storage's store of decoded results is kept for. Regenerated whenever one
# of the two changes (they are configure dependencies).
#
# Use: include(cpp/formats/bcpack-identity.cmake) after the formats target,
#      vicious_bcpack_builtin(<target>)

# `file`'s bytes as the body of a C array, 32 a line, into `out`.
function(vicious_bytes_as_array file out)
  file(READ "${file}" hex HEX)
  string(REGEX REPLACE "(................................................................)" "\\1\n" hex "${hex}")
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," hex "${hex}")
  set(${out} "${hex}" PARENT_SCOPE)
endfunction()

function(vicious_bcpack_builtin target)
  set(root "${CMAKE_CURRENT_SOURCE_DIR}/cpp/formats")
  set(made "${CMAKE_CURRENT_BINARY_DIR}/generated/bcpack_builtin.cpp")
  vicious_bytes_as_array("${root}/bcpack-tables.bin" tables)
  vicious_bytes_as_array("${root}/bcpack.cpp" source)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
               "${root}/bcpack-tables.bin" "${root}/bcpack.cpp" "${root}/bcpack-identity.cmake")
  set(text "// Made by cpp/formats/bcpack-identity.cmake from cpp/formats/bcpack-tables.bin
// and cpp/formats/bcpack.cpp: the decoder's builtin bytes. Not to be edited.
#include <stddef.h>
#include <stdint.h>

#include \"bridge/formats.h\"

namespace {

const uint8_t tables[] = {
${tables}
};

const uint8_t source[] = {
${source}
};

}  // namespace

extern \"C\" void vicious_bcpack_builtin(const uint8_t** tables_out, size_t* tables_len, const uint8_t** source_out,
                                       size_t* source_len) {
    *tables_out = tables;
    *tables_len = sizeof tables;
    *source_out = source;
    *source_len = sizeof source;
}
")
  # Written only when it differs, so a configure alone rebuilds nothing.
  set(was "")
  if(EXISTS "${made}")
    file(READ "${made}" was)
  endif()
  if(NOT was STREQUAL text)
    file(WRITE "${made}" "${text}")
  endif()
  target_sources(${target} PRIVATE "${made}")
endfunction()
