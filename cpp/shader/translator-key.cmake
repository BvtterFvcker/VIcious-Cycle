# The translator's sources keys (shader/translator.h): SHA-256 of C++ files of
# the translator, each as its length and bytes, in path order. Recomputed
# whenever one of them changes (they are configure dependencies).
#
#   sources key   every source and header of the translator but
#                 - the data files of the rules by hash (OWN_RULES),
#                 - the files no translation passes through (UNUSED),
#                 - the files only programs with listed structure walks reach
#                   (WALKS);
#   walks key     the WALKS files; it goes into the rules of those programs
#                 (by_hash::rules_for), which are translated again alone.
#
# Headers stay in the sources key: any translating file may include them. The
# build stops if a translating file includes a header of an UNUSED folder.
#
# translator-key-kept.txt: lines "<computed key> <key to use>". A change of the
# sources that leaves every translation as it was, but those whose own rules
# (by_hash::rules_for) changed with it, keeps the key from before, so that only
# the programs named are translated again. A line goes in only once the records
# of every program's translation before and after (test_translator write) show
# that nothing else differs. Any later change computes another key.
#
# Use: include(cpp/shader/translator-key.cmake) after the translator target,
#      vicious_translator_key(<target>)

# The digest of `files` (relative to `root`, sorted) in `out`.
function(vicious_files_key out root files)
  set(all "")
  foreach(f IN LISTS files)
    file(READ "${root}/${f}" text HEX)
    string(LENGTH "${text}" digits)
    math(EXPR bytes "${digits} / 2")
    string(APPEND all "${f}:${bytes}:${text};")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${root}/${f}")
  endforeach()
  string(SHA256 key "${all}")
  set(${out} "${key}" PARENT_SCOPE)
endfunction()

function(vicious_translator_key target)
  set(OWN_RULES "shader/emit/by_hash_tables.cpp" "shader/emit/sites_table.cpp")
  set(UNUSED "shader/replace/replace.cpp" "shader/replace/replace.h" "shader/gfx10/print.cpp" "shader/emit/rect.cpp")
  set(WALKS "shader/emit/rayquery.cpp" "shader/emit/sites.cpp")

  set(root "${CMAKE_CURRENT_SOURCE_DIR}/cpp")
  file(GLOB_RECURSE files RELATIVE "${root}" CONFIGURE_DEPENDS
       "${root}/shader/*.h" "${root}/shader/*.cpp")
  list(APPEND files "bridge/shader.h" "bridge/translator.h")
  foreach(f IN LISTS OWN_RULES UNUSED WALKS)
    if(NOT f IN_LIST files)
      message(FATAL_ERROR "translator key: ${f} is not there: mend its list in translator-key.cmake")
    endif()
  endforeach()
  list(REMOVE_ITEM files ${OWN_RULES} ${UNUSED} ${WALKS})
  list(SORT files)
  # (abi.cpp is the way in from outside: it calls the replacements, no
  # translation does.)
  foreach(f IN LISTS files WALKS)
    file(STRINGS "${root}/${f}" outside REGEX "^#include \"shader/replace/")
    if(outside AND NOT f STREQUAL "shader/abi.cpp")
      message(FATAL_ERROR "translator key: ${f} includes the replacements, which the key leaves out")
    endif()
  endforeach()

  vicious_files_key(key "${root}" "${files}")
  set(kept_file "${root}/shader/translator-key-kept.txt")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${kept_file}")
  message(STATUS "translator key: ${key}")
  if(EXISTS "${kept_file}")
    file(STRINGS "${kept_file}" kept REGEX "^${key} [0-9a-f]+$")
    if(kept)
      string(REGEX REPLACE "^[0-9a-f]+ " "" key "${kept}")
      message(STATUS "translator key: kept as ${key}")
    endif()
  endif()
  vicious_files_key(walks "${root}" "${WALKS}")
  target_compile_definitions(${target} PRIVATE VICIOUS_SHADER_SOURCES_KEY="${key}" VICIOUS_SHADER_WALKS_KEY="${walks}")
endfunction()
