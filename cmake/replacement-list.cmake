# This build's replacement shaders as C++ initializers, one a line:
# {"<file name>", "<SHA-256, lower-case hex>"}, for each name in NAMES (one a
# line) of the files in FOLDER;
# written to OUT through a file beside it, so a compile never reads half of
# it. A name with no file fails the build; a file in FOLDER with no name
# (the output of a source that is gone) is deleted.
#
# Use: cmake -DNAMES=<names file> -DFOLDER=<folder> -DOUT=<file> -P replacement-list.cmake
file(STRINGS "${NAMES}" names)
set(text "// This build's replacement shaders, each file's name and SHA-256 (cmake/replacement-list.cmake).\n")
foreach(name IN LISTS names)
  set(path "${FOLDER}/${name}")
  if(NOT EXISTS "${path}")
    message(FATAL_ERROR "replacement shaders' list: ${path} was not made")
  endif()
  file(SHA256 "${path}" sum)
  string(APPEND text "{\"${name}\", \"${sum}\"},\n")
endforeach()
file(GLOB present "${FOLDER}/*")
foreach(path IN LISTS present)
  get_filename_component(file "${path}" NAME)
  list(FIND names "${file}" listed)
  if(NOT IS_DIRECTORY "${path}" AND listed EQUAL -1)
    file(REMOVE "${path}")
    message(STATUS "replacement shaders: ${file} deleted (no source)")
  endif()
endforeach()
file(WRITE "${OUT}.part" "${text}")
file(RENAME "${OUT}.part" "${OUT}")
