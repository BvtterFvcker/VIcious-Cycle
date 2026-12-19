# The translator's sources key (shader/translator.h): the SHA-256 of every
# C++ source and header of the translator, each as its length and bytes, in
# path order, but the data files of the rules by hash. Recomputed whenever
# one of them changes (they are configure dependencies).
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
function(vicious_translator_key target)
  set(root "${CMAKE_CURRENT_SOURCE_DIR}/cpp")
  file(GLOB_RECURSE files RELATIVE "${root}" CONFIGURE_DEPENDS
       "${root}/shader/*.h" "${root}/shader/*.cpp")
  list(APPEND files "bridge/shader.h" "bridge/translator.h")
  list(REMOVE_ITEM files "shader/emit/by_hash_tables.cpp" "shader/emit/sites_table.cpp")
  list(SORT files)
  set(all "")
  foreach(f IN LISTS files)
    file(READ "${root}/${f}" text HEX)
    string(LENGTH "${text}" digits)
    math(EXPR bytes "${digits} / 2")
    string(APPEND all "${f}:${bytes}:${text};")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${root}/${f}")
  endforeach()
  string(SHA256 key "${all}")
  set(kept_file "${root}/shader/translator-key-kept.txt")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${kept_file}")
  if(EXISTS "${kept_file}")
    file(STRINGS "${kept_file}" kept REGEX "^${key} [0-9a-f]+$")
    if(kept)
      string(REGEX REPLACE "^[0-9a-f]+ " "" key "${kept}")
    endif()
  endif()
  target_compile_definitions(${target} PRIVATE VICIOUS_SHADER_SOURCES_KEY="${key}")
endfunction()
