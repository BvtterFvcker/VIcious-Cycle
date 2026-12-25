# The replacement shaders (shaders\replace, its README.md), which the layer
# loads compiled from build\shader-replace (VICIOUS_SHADER_REPLACE,
# cpp\app\main.cpp; beside the build folders, so both builds share it and
# an exe in build\<preset> finds it on its own): each `<16 hex>.<stage>.hlsl` compiled into
# `<16 hex>.<stage>.dxil`, and a `.views` or `.interface` file beside a source
# copied beside its output. Built so that no build of the program leaves them
# out or behind their sources: an output is made again when it is missing,
# or older than its source or than any include (`*.hlsli`, `*.h` under
# shaders). A misnamed file fails the configure, a file that does not
# compile fails the build.
#
# The compiler is dxc: the one the DXC environment variable names at
# configure, else the newest of the Windows Kits, else dxc on the path;
# none found fails the configure.
# Flags: -O3 (dxc's default, stated); validation on, which also writes the
# container's hash (native D3D12 refuses a container without one outside
# developer mode); -Qstrip_reflect drops the reflection part, which no
# runtime reads; -Gis (IEEE strictness), so -O3 attaches no fast-math flags
# (no NaN, no infinity, no signed zero) to float operations: the console's
# legacy multiply (0 times infinity or NaN is 0) and signed-zero guards keep
# their meaning. Left off a source that uses min16 types, since validation
# refuses the precise mark on minimum-precision instructions. Each output is
# written beside itself and renamed, so a reader never sees half a file and a
# failed compile keeps the old one.
#
# This build's list: once they are made, each output's name and SHA-256
# go into replacement_list.inc in the build folder (replacement-list.cmake),
# which cpp\gpu\pipeline\shader_replace.cpp compiles in; the game uses a
# replacement only when its files in the folder are the ones listed.
#
# One set: shaders\replace into build\shader-replace. A changed source
# replaces its output in place; an output whose source is gone is deleted
# when the list is written. A source whose first line is `// build: <flags>`
# is compiled with those flags added (-enable-16bit-types, say).
#
# Use: include(cmake/replacement-shaders.cmake), then
#      vicious_replacement_shaders(<target name>): a target of the default
#      build that makes them all; VICIOUS_REPLACEMENT_LIST is then the list's
#      path.

function(vicious_replacement_shaders target)
  set(shaders "${CMAKE_SOURCE_DIR}/shaders")

  if(NOT "$ENV{DXC}" STREQUAL "")
    set(dxc "$ENV{DXC}")
  else()
    file(GLOB kits LIST_DIRECTORIES true "C:/Program Files (x86)/Windows Kits/10/bin/*")
    set(found)
    foreach(kit IN LISTS kits)
      if(EXISTS "${kit}/x64/dxc.exe")
        list(APPEND found "${kit}/x64/dxc.exe")
      endif()
    endforeach()
    if(found)
      list(SORT found)
      list(GET found -1 dxc)
    else()
      find_program(VICIOUS_DXC_ON_PATH dxc)
      set(dxc "${VICIOUS_DXC_ON_PATH}")
    endif()
  endif()

  file(GLOB_RECURSE includes CONFIGURE_DEPENDS "${shaders}/*.hlsli" "${shaders}/*.h")
  set(hex "[0-9a-f][0-9a-f][0-9a-f][0-9a-f]")
  set(made)
  set(listed)
  set(misnamed)
  set(sources "${shaders}/replace")
  set(out "${CMAKE_SOURCE_DIR}/build/shader-replace")
  file(GLOB files CONFIGURE_DEPENDS "${sources}/*.hlsl" "${sources}/*.views" "${sources}/*.interface")
  list(SORT files)
  foreach(path IN LISTS files)
    get_filename_component(file "${path}" NAME)
    if(NOT file MATCHES "^(${hex}${hex}${hex}${hex})\\.(compute|pixel|vertex|mesh)\\.(hlsl|views|interface)$")
      list(APPEND misnamed "${path}: not named <16 hex digits>.<compute|pixel|vertex|mesh>.<hlsl|views|interface>")
      continue()
    endif()
    set(name "${CMAKE_MATCH_1}.${CMAKE_MATCH_2}")
    set(stage "${CMAKE_MATCH_2}")
    set(kind "${CMAKE_MATCH_3}")
    if(NOT kind STREQUAL "hlsl")
      add_custom_command(OUTPUT "${out}/${name}.${kind}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${out}"
        COMMAND "${CMAKE_COMMAND}" -E copy "${path}" "${out}/${name}.${kind}"
        DEPENDS "${path}"
        VERBATIM)
      list(APPEND made "${out}/${name}.${kind}")
      list(APPEND listed "${name}.${kind}")
      continue()
    endif()
    file(STRINGS "${path}" first LIMIT_COUNT 1)
    set(extra)
    if(first MATCHES "^// build: (.+)$")
      separate_arguments(extra NATIVE_COMMAND "${CMAKE_MATCH_1}")
    endif()
    file(STRINGS "${path}" min16 REGEX "min16" LIMIT_COUNT 1)
    set(strict -Gis)
    if(min16)
      set(strict)
    endif()
    if(stage STREQUAL "compute")
      set(profile cs_6_6)
    elseif(stage STREQUAL "pixel")
      set(profile ps_6_6)
    elseif(stage STREQUAL "vertex")
      set(profile vs_6_6)
    else()
      set(profile ms_6_6)
    endif()
    add_custom_command(OUTPUT "${out}/${name}.dxil"
      COMMAND "${CMAKE_COMMAND}" -E make_directory "${out}"
      COMMAND "${dxc}" -nologo -T ${profile} -E main -HV 2021 -O3 -Qstrip_reflect ${strict} ${extra} "${path}"
              -Fo "${out}/${name}.dxil.part"
      COMMAND "${CMAKE_COMMAND}" -E rename "${out}/${name}.dxil.part" "${out}/${name}.dxil"
      DEPENDS "${path}" ${includes}
      COMMENT "dxc: ${name}"
      VERBATIM)
    list(APPEND made "${out}/${name}.dxil")
    list(APPEND listed "${name}.dxil")
  endforeach()
  if(misnamed)
    list(JOIN misnamed "\n" text)
    message(FATAL_ERROR "replacement shaders:\n${text}")
  endif()
  if(made MATCHES "\\.dxil" AND (NOT dxc OR dxc MATCHES "-NOTFOUND$"))
    message(FATAL_ERROR "replacement shaders: no dxc found (Windows Kits, path); name the compiler in DXC")
  endif()
  # The names made, written at configure (only when they change); their
  # SHA-256 at build time, once the outputs are made.
  set(names_text "")
  foreach(file IN LISTS listed)
    string(APPEND names_text "${file}\n")
  endforeach()
  set(generated "${CMAKE_BINARY_DIR}/generated")
  file(CONFIGURE OUTPUT "${generated}/replacement-names.txt" CONTENT "${names_text}")
  add_custom_command(OUTPUT "${generated}/replacement_list.inc"
    COMMAND "${CMAKE_COMMAND}" "-DNAMES=${generated}/replacement-names.txt"
            "-DFOLDER=${CMAKE_SOURCE_DIR}/build/shader-replace"
            "-DOUT=${generated}/replacement_list.inc" -P "${CMAKE_SOURCE_DIR}/cmake/replacement-list.cmake"
    DEPENDS ${made} "${generated}/replacement-names.txt" "${CMAKE_SOURCE_DIR}/cmake/replacement-list.cmake"
    COMMENT "replacement shaders: this build's list"
    VERBATIM)
  # The start probe of the host's float minimum and maximum for two zeros
  # (shaders\probe\zeros.compute.hlsl, cpp\gpu\host\zeroprobe.cpp): its
  # DXIL as a C array in a header of the build folder, written by dxc (-Fh).
  set(probe "${shaders}/probe/zeros.compute.hlsl")
  add_custom_command(OUTPUT "${generated}/zero_probe_dxil.h"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${generated}"
    COMMAND "${dxc}" -nologo -T cs_6_0 -E main -HV 2021 -O3 -Qstrip_reflect "${probe}"
            -Vn ZERO_PROBE_DXIL -Fh "${generated}/zero_probe_dxil.h.part"
    COMMAND "${CMAKE_COMMAND}" -E rename "${generated}/zero_probe_dxil.h.part" "${generated}/zero_probe_dxil.h"
    DEPENDS "${probe}"
    COMMENT "dxc: the start probe of zeros"
    VERBATIM)
  add_custom_target(${target} ALL DEPENDS ${made} "${generated}/replacement_list.inc" "${generated}/zero_probe_dxil.h")
  set(VICIOUS_REPLACEMENT_LIST "${generated}/replacement_list.inc" PARENT_SCOPE)
  set(VICIOUS_ZERO_PROBE_HEADER "${generated}/zero_probe_dxil.h" PARENT_SCOPE)
endfunction()
