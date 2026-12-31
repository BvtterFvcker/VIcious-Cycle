# VIcious Cycle: vicious.exe, all our C++. Presets: diag, release, tracy
# (CMakePresets.json). Run from a Visual Studio x64 developer prompt.
cmake_minimum_required(VERSION 3.25)
project(VIcious LANGUAGES CXX RC)
# A full release's number ("1.0"): the exe's file info, the launcher, F1 and the log show it.
# Empty in every other build, which shows none.
set(VICIOUS_RELEASE "4.0")
string(REPLACE "." "," VICIOUS_RELEASE_NUMBERS "${VICIOUS_RELEASE}")
configure_file(cmake/version.h.in ${CMAKE_BINARY_DIR}/generated/vicious_version.h @ONLY)

if(NOT MSVC)
  message(FATAL_ERROR "vicious.exe is built with MSVC (cl) only")
endif()

# The build's switches, comma-separated: diagnostics (debug lines and the
# debugging switches), tracy (the profiler client), aftermath (NVIDIA's
# Aftermath).
set(VICIOUS_FEATURES "diagnostics" CACHE STRING "the build's switches: diagnostics, tracy, aftermath (comma-separated, may be empty)")

# --- the replacement shaders, compiled by dxc ------------------------------------
include(cmake/replacement-shaders.cmake)
vicious_replacement_shaders(vicious_shaders)

# --- vicious.exe ----------------------------------------------------------------
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# The DLL C runtime (msvcrt).
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT ProgramDatabase)
set(CMAKE_CXX_FLAGS_RELEASE "/O2 /Ob3 /Oi /GS- /DNDEBUG /arch:AVX2")
# No folder of the PC that built it in the program: the file names the code
# names start at the project's folder (C and C++), and the program names its
# debug file alone (/PDBALTPATH, below).
file(TO_NATIVE_PATH "${CMAKE_SOURCE_DIR}" vicious_root_native)
add_compile_options("/d1trimfile:${vicious_root_native}")
# The same source makes the same program, byte for byte: no time of day in it.
add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/Brepro>)
add_link_options(/Brepro)
# Whole-program optimization: /GL on every object, /LTCG at lib and link,
# so calls across our libraries inline.
include(CheckIPOSupported)
check_ipo_supported(RESULT ipo_ok OUTPUT ipo_why LANGUAGES CXX)
if(ipo_ok)
  set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
  # The link makes the code: eight threads (the most it takes, four unless said).
  add_link_options($<$<CONFIG:Release>:/CGTHREADS:8>)
else()
  message(WARNING "no whole-program optimization: ${ipo_why}")
endif()

# (4324: a structure padded to its cache line, always meant.)
set(cxx_options "$<$<COMPILE_LANGUAGE:CXX>:/EHsc;/W4;/wd4324;/permissive-;/utf-8>")

# --- our C++ libraries (cpp\<area>\), each with its C interface in cpp\bridge\<area>.h
add_library(vicious_pipeline STATIC cpp/pipeline/cache.cpp)
target_include_directories(vicious_pipeline PUBLIC cpp)
target_link_libraries(vicious_pipeline PUBLIC vicious_blake3)
target_compile_options(vicious_pipeline PRIVATE ${cxx_options})
target_compile_definitions(vicious_pipeline PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)

add_library(vicious_simd STATIC cpp/simd/cpu.cpp cpp/simd/bytes.cpp cpp/simd/floats.cpp cpp/simd/config.cpp)
target_include_directories(vicious_simd PUBLIC cpp)
target_compile_options(vicious_simd PRIVATE ${cxx_options})
target_compile_definitions(vicious_simd PRIVATE NOMINMAX)
# The process's choice (config.cpp) is logged.
target_link_libraries(vicious_simd PUBLIC vicious_core)

add_library(vicious_pe STATIC cpp/pe/image.cpp cpp/pe/layout.cpp)
target_include_directories(vicious_pe PUBLIC cpp)
target_compile_options(vicious_pe PRIVATE ${cxx_options})
target_compile_definitions(vicious_pe PRIVATE NOMINMAX)

# hle/zlib.cpp: the inflate of dstorage, the translator and the SGD5 records.
add_library(vicious_formats STATIC cpp/formats/texture.cpp cpp/formats/bcpack.cpp cpp/formats/gfx.cpp cpp/formats/xma.cpp
  cpp/hle/zlib.cpp)
target_include_directories(vicious_formats PUBLIC cpp)
target_compile_options(vicious_formats PRIVATE ${cxx_options})
target_compile_definitions(vicious_formats PRIVATE NOMINMAX)
# The BCPack decoder's tables and its source, built into the program.
include(cpp/formats/bcpack-tables.cmake)
vicious_bcpack_builtin(vicious_formats)

# The core (Hydrogen phase 7.2): the log, the user's folders and the guard
# that keeps game data out of the source tree, the pad's keys.
add_library(vicious_core STATIC cpp/core/log.cpp cpp/core/log_targets.cpp cpp/core/paths.cpp cpp/core/commit.cpp cpp/core/calltimes.cpp
            cpp/core/steps.cpp cpp/core/text.cpp cpp/core/bothways.cpp)
target_include_directories(vicious_core PUBLIC cpp)
target_compile_options(vicious_core PRIVATE ${cxx_options})
target_compile_definitions(vicious_core PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
# The source tree's folder, for the diagnostics build alone (its saves\ when
# nothing else names them); the players' build has no folder of the PC that
# built it.
if(VICIOUS_FEATURES MATCHES "(^|,)diagnostics(,|$)")
  target_compile_definitions(vicious_core PRIVATE VICIOUS_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
endif()
if(VICIOUS_FEATURES MATCHES "diagnostics")
  target_compile_definitions(vicious_core PRIVATE VICIOUS_DIAGNOSTICS)
endif()

add_library(vicious_shader STATIC cpp/shader/abi.cpp cpp/shader/dxbc/dxbc.cpp cpp/shader/emit/alike.cpp cpp/shader/emit/baskets.cpp cpp/shader/emit/by_hash.cpp cpp/shader/emit/by_hash_tables.cpp cpp/shader/emit/container.cpp cpp/shader/emit/copyjoins.cpp cpp/shader/emit/corners.cpp cpp/shader/emit/emit.cpp cpp/shader/emit/env.cpp cpp/shader/emit/front.cpp cpp/shader/emit/evenwaits.cpp cpp/shader/emit/gates.cpp cpp/shader/emit/halves.cpp cpp/shader/emit/hoist.cpp cpp/shader/emit/host.cpp cpp/shader/emit/intersect.cpp cpp/shader/emit/join_reads.cpp cpp/shader/emit/lane_pairs.cpp cpp/shader/emit/lower_buffer.cpp cpp/shader/emit/lower_ds.cpp cpp/shader/emit/lower_exit.cpp cpp/shader/emit/lower_export.cpp cpp/shader/emit/lower_image.cpp cpp/shader/emit/lower_int.cpp cpp/shader/emit/lower_interp.cpp cpp/shader/emit/lower_lanes.cpp cpp/shader/emit/lower_memory.cpp cpp/shader/emit/lower_new.cpp cpp/shader/emit/lower_ops.cpp cpp/shader/emit/lower_regions.cpp cpp/shader/emit/lower_run.cpp cpp/shader/emit/lower_smem.cpp cpp/shader/emit/lower_sop.cpp cpp/shader/emit/lower_threads.cpp cpp/shader/emit/lower_user.cpp cpp/shader/emit/lower_valu.cpp cpp/shader/emit/lower_valu16.cpp cpp/shader/emit/lower_write.cpp cpp/shader/emit/made.cpp cpp/shader/emit/meshcounts.cpp cpp/shader/emit/meshearly.cpp cpp/shader/emit/meshexact.cpp cpp/shader/emit/meshfold.cpp cpp/shader/emit/meshkeep.cpp cpp/shader/emit/bothhalves.cpp cpp/shader/emit/module.cpp cpp/shader/emit/notches.cpp cpp/shader/emit/notes.cpp cpp/shader/emit/optimise.cpp cpp/shader/emit/own_bits.cpp cpp/shader/emit/passcheck.cpp cpp/shader/emit/pc_forms.cpp cpp/shader/emit/plain_mul.cpp cpp/shader/emit/quad_steps.cpp cpp/shader/emit/rayquery.cpp cpp/shader/emit/rect.cpp cpp/shader/emit/relief.cpp cpp/shader/emit/sampler.cpp cpp/shader/emit/shader.cpp cpp/shader/emit/sites.cpp cpp/shader/emit/sites_table.cpp cpp/shader/emit/skins.cpp cpp/shader/emit/swaps.cpp cpp/shader/emit/threading.cpp cpp/shader/emit/twin_form.cpp cpp/shader/emit/validator.cpp cpp/shader/emit/wave.cpp cpp/shader/emit/whole_numbers.cpp cpp/shader/gfx10/names.cpp cpp/shader/gfx10/operands.cpp cpp/shader/gfx10/print.cpp cpp/shader/gfx10/walk.cpp cpp/shader/io/io.cpp cpp/shader/ir/build.cpp cpp/shader/ir/graph.cpp cpp/shader/native/native.cpp cpp/shader/replace/replace.cpp cpp/shader/resource/resource.cpp cpp/shader/spill/spill.cpp cpp/shader/structure/bools.cpp cpp/shader/structure/lanes.cpp cpp/shader/translator.cpp cpp/shader/twin/twin.cpp)
target_include_directories(vicious_shader PUBLIC cpp)
target_compile_options(vicious_shader PRIVATE ${cxx_options})
target_compile_definitions(vicious_shader PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
# The replacement shaders' fingerprint is a BLAKE3 (cpp/pipeline).
target_link_libraries(vicious_shader PUBLIC vicious_core vicious_pipeline vicious_formats)
# The translator's diagnostics (VICIOUS_DIAGNOSTICS).
if(VICIOUS_FEATURES MATCHES "diagnostics")
  target_compile_definitions(vicious_shader PUBLIC VICIOUS_DIAGNOSTICS)
endif()
# The shader cache's key of the translator (shader/translator.h).
include(cpp/shader/translator-key.cmake)
vicious_translator_key(vicious_shader)

# The Tracy client (cpp\tracy over third_party\tracy, Tracy 0.14.1, BSD-3-Clause):
# only in a build with the `tracy` feature (the tracy preset). Its options:
# on demand, 127.0.0.1 only, no call stacks, sampling,
# system tracing, context switches, crash handler or code transfer.
if(VICIOUS_FEATURES MATCHES "(^|,)tracy(,|$)")
  add_library(vicious_tracy STATIC cpp/tracy/tracy.cpp third_party/tracy/public/TracyClient.cpp)
  target_include_directories(vicious_tracy PUBLIC cpp PRIVATE third_party/tracy/public)
  target_compile_options(vicious_tracy PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/EHsc;/utf-8>)
  target_compile_definitions(vicious_tracy PRIVATE
    TRACY_ENABLE TRACY_ON_DEMAND TRACY_ONLY_LOCALHOST TRACY_NO_CALLSTACK TRACY_NO_SAMPLING
    TRACY_NO_SYSTEM_TRACING TRACY_NO_CONTEXT_SWITCH TRACY_NO_CRASH_HANDLER TRACY_NO_CODE_TRANSFER
    TRACY_NO_VSYNC_CAPTURE NOMINMAX WIN32_LEAN_AND_MEAN)
  set(vicious_extra_libs vicious_tracy)
endif()

# D3D12 Memory Allocator (third_party\d3d12ma, MIT, unchanged) and the
# layer's C functions over it (shim.cpp): the streamed textures' heaps
# (cpp\gpu\memory\texheap.cpp).
add_library(vicious_d3d12ma STATIC third_party/d3d12ma/D3D12MemAlloc.cpp third_party/d3d12ma/shim.cpp)
target_compile_options(vicious_d3d12ma PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/EHsc;/W0;/utf-8>)

# The graphics layer's C++ modules (cpp\gpu): the device and its DXGI side,
# fences, frame pacing, the frame waits, root and command signatures,
# samplers, root view sizes, the host queues' switches, which console, PIX
# and the count of host objects made; and its memory (cpp\gpu\memory): the
# account by pool, the heaps, staging, allocators, the card's budget and
# time, reserved buffers, the bus and RAM accounts, the streamed textures'
# heaps and the streaming arena (cpp\bridge\gpu.h and gpumem.h).
add_library(vicious_gpu STATIC cpp/gpu/common.cpp cpp/gpu/console.cpp cpp/gpu/device.cpp cpp/gpu/dxgi.cpp
  cpp/gpu/commands/submitzones.cpp
  cpp/gpu/fence.cpp cpp/gpu/frame.cpp cpp/gpu/framewaits.cpp cpp/gpu/made.cpp cpp/gpu/pix.cpp cpp/gpu/queues.cpp
  cpp/gpu/root.cpp cpp/gpu/rootsize.cpp cpp/gpu/sampler.cpp cpp/gpu/share.cpp cpp/gpu/signature.cpp
  cpp/gpu/memory/allocators.cpp cpp/gpu/memory/cardmem.cpp cpp/gpu/memory/cardrank.cpp cpp/gpu/memory/cardreal.cpp cpp/gpu/memory/cardzones.cpp cpp/gpu/memory/dynres.cpp cpp/gpu/memory/frametime.cpp cpp/gpu/memory/framecap.cpp cpp/gpu/memory/heaps.cpp
  cpp/gpu/memory/hostmem.cpp cpp/gpu/memory/pager.cpp cpp/gpu/memory/ramacct.cpp cpp/gpu/memory/sparse.cpp cpp/gpu/memory/staging.cpp cpp/gpu/memory/texheap.cpp cpp/gpu/memory/twinroom.cpp cpp/gpu/memory/wcdemand.cpp)
target_include_directories(vicious_gpu PUBLIC cpp)
target_link_libraries(vicious_gpu PUBLIC vicious_core PRIVATE vicious_shader vicious_d3d12ma dxgi pdh user32)
target_compile_options(vicious_gpu PRIVATE ${cxx_options})
target_compile_definitions(vicious_gpu PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(VICIOUS_FEATURES MATCHES "diagnostics")
  target_compile_definitions(vicious_gpu PRIVATE VICIOUS_DIAGNOSTICS)
endif()
if(VICIOUS_FEATURES MATCHES "(^|,)tracy(,|$)")
  target_compile_definitions(vicious_gpu PRIVATE VICIOUS_TRACY)
  target_link_libraries(vicious_gpu PRIVATE vicious_tracy)
endif()

# The title image's loading (cpp\loader): the image copy, the stubs of
# unimplemented imports, the static TLS rewrite, the after-call hook (with
# its MASM thunk), the diagnostics build's TLS write watch, the crash
# report, the stack dump, the mapped images and their thread notices,
# detours and small hooks (cpp\bridge\loader.h).
enable_language(ASM_MASM)
enable_language(C)
# libopus 1.5.2 (third_party\opus, BSD-3-Clause): the APU's Opus decoder
# (cpp\hle\audio\opus_streams.cpp). The float build with its x86 kernels;
# no DRED, OSCE or deep PLC, no tests, programs or install.
set(OPUS_DRED OFF)
set(OPUS_OSCE OFF)
set(OPUS_BUILD_TESTING OFF)
set(OPUS_BUILD_PROGRAMS OFF)
set(OPUS_BUILD_SHARED_LIBRARY OFF)
set(OPUS_INSTALL_PKG_CONFIG_MODULE OFF)
set(OPUS_INSTALL_CMAKE_CONFIG_MODULE OFF)
# Compiled for AVX2 like the rest; the same samples to the bit, so no loose
# float options here.
set(OPUS_X86_PRESUME_SSE4_1 ON)
set(OPUS_X86_PRESUME_AVX2 ON)
set(BUILD_TESTING OFF)
add_subdirectory(third_party/opus EXCLUDE_FROM_ALL)
unset(BUILD_TESTING)
target_compile_options(opus PRIVATE $<$<COMPILE_LANGUAGE:C>:/arch:AVX2>)
# Zydis 4.1.1 with Zycore 1.5.2 (third_party\zydis, MIT): the x86-64 decoder
# of the console instructions, the data mover and the replay detours. The
# decoder only: no formatter, no encoder.
add_library(vicious_zydis STATIC
  third_party/zydis/src/Decoder.c third_party/zydis/src/DecoderData.c third_party/zydis/src/MetaInfo.c
  third_party/zydis/src/Mnemonic.c third_party/zydis/src/Register.c third_party/zydis/src/Segment.c
  third_party/zydis/src/SharedData.c third_party/zydis/src/String.c third_party/zydis/src/Utils.c
  third_party/zydis/src/Zydis.c)
target_include_directories(vicious_zydis PUBLIC third_party/zydis/include third_party/zydis/dependencies/zycore/include
  PRIVATE third_party/zydis/src)
target_compile_definitions(vicious_zydis PUBLIC ZYDIS_STATIC_BUILD ZYCORE_STATIC_BUILD ZYDIS_DISABLE_ENCODER
  ZYDIS_DISABLE_FORMATTER)
# The exe's TLS directory and the room at the start of its block. The linker
# finds the directory by its name in a plain object only, so this file is
# compiled as it stands, without /GL.
add_library(vicious_tls_home OBJECT cpp/loader/tls_home.cpp)
target_include_directories(vicious_tls_home PRIVATE cpp)
target_compile_options(vicious_tls_home PRIVATE ${cxx_options})
target_compile_definitions(vicious_tls_home PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
set_target_properties(vicious_tls_home PROPERTIES INTERPROCEDURAL_OPTIMIZATION_RELEASE OFF
  INTERPROCEDURAL_OPTIMIZATION OFF)
add_library(vicious_loader STATIC cpp/loader/prepare.cpp cpp/loader/thunks.cpp cpp/loader/tls.cpp
  $<TARGET_OBJECTS:vicious_tls_home> cpp/loader/after.cpp cpp/loader/after.asm cpp/loader/tls_watch.cpp cpp/loader/crash.cpp cpp/loader/crashdump.cpp cpp/loader/crashtext.cpp cpp/loader/stacks.cpp
  cpp/loader/threads.cpp cpp/loader/windows.cpp cpp/loader/detour.cpp cpp/loader/callhook.cpp cpp/loader/hooks.cpp
  cpp/loader/console_insn.cpp cpp/loader/relocate.cpp cpp/loader/replay.cpp cpp/loader/replay.asm)
target_include_directories(vicious_loader PUBLIC cpp)
target_compile_options(vicious_loader PRIVATE ${cxx_options})
target_compile_definitions(vicious_loader PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(vicious_loader PUBLIC vicious_core vicious_pipeline vicious_pe vicious_zydis)

# The graphics layer's title-memory mirror (cpp\gpu\mirror): the host copies
# of title memory and their tables, the write watch, the reservations, the
# write-combined heap and its feed, the place line, the copies' pieces and
# slabs, reads in place (with its MASM copy), the buffer fetch ahead,
# streamed buffers, the copies back (cpp\bridge\gpumirror.h). The
# compares use vicious_simd, the read backs' hashes BCrypt.
add_library(vicious_gpu_mirror STATIC cpp/gpu/mirror/askwhy.cpp cpp/gpu/mirror/bufahead.cpp cpp/gpu/mirror/byaddress.cpp
  cpp/gpu/mirror/copyback.cpp cpp/gpu/mirror/copyslab.cpp cpp/gpu/mirror/copystat.cpp cpp/gpu/mirror/heapfeed.cpp cpp/gpu/mirror/ownedslab.cpp
  cpp/gpu/mirror/nativeplace.cpp cpp/gpu/mirror/pieces.cpp cpp/gpu/mirror/placeline.cpp cpp/gpu/mirror/readbacks.cpp
  cpp/gpu/mirror/readinplace.asm
  cpp/gpu/mirror/regions.cpp cpp/gpu/mirror/safecopy.cpp cpp/gpu/mirror/shadow_copy.cpp cpp/gpu/mirror/shadow_exports.cpp
  cpp/gpu/mirror/shadow_table.cpp cpp/gpu/mirror/streamed.cpp cpp/gpu/mirror/titlemem.cpp
  cpp/gpu/mirror/vmcalls.cpp cpp/gpu/mirror/watch.cpp cpp/gpu/mirror/wcheap.cpp cpp/gpu/mirror/writers.cpp)
target_include_directories(vicious_gpu_mirror PUBLIC cpp)
target_link_libraries(vicious_gpu_mirror PRIVATE vicious_simd bcrypt)
target_compile_options(vicious_gpu_mirror PRIVATE ${cxx_options})
target_compile_definitions(vicious_gpu_mirror PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(VICIOUS_FEATURES MATCHES "diagnostics")
  target_compile_definitions(vicious_gpu_mirror PRIVATE VICIOUS_DIAGNOSTICS)
endif()
if(VICIOUS_FEATURES MATCHES "(^|,)tracy(,|$)")
  target_compile_definitions(vicious_gpu_mirror PRIVATE VICIOUS_TRACY)
  target_link_libraries(vicious_gpu_mirror PRIVATE vicious_tracy)
endif()

# The resource modules' plain rules (formats, sizes, footprints, the object
# tables, planes, texture levels): shared by the resource library and its
# test, with no calls into the other resource files.
add_library(vicious_gpu_resource_rules STATIC cpp/gpu/resource/resource.cpp cpp/gpu/resource/formatviews.cpp
  cpp/gpu/resource/object.cpp cpp/gpu/resource/planes.cpp cpp/gpu/resource/texlevels.cpp)
target_include_directories(vicious_gpu_resource_rules PUBLIC cpp)
target_link_libraries(vicious_gpu_resource_rules PRIVATE vicious_gpu vicious_formats)
target_compile_options(vicious_gpu_resource_rules PRIVATE ${cxx_options})
target_compile_definitions(vicious_gpu_resource_rules PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(VICIOUS_FEATURES MATCHES "diagnostics")
  target_compile_definitions(vicious_gpu_resource_rules PRIVATE VICIOUS_DIAGNOSTICS)
endif()
if(VICIOUS_FEATURES MATCHES "(^|,)tracy(,|$)")
  target_compile_definitions(vicious_gpu_resource_rules PRIVATE VICIOUS_TRACY)
  target_link_libraries(vicious_gpu_resource_rules PRIVATE vicious_tracy)
endif()

# The resource modules (cpp\gpu\resource\): textures and their host copies,
# the title's resource objects, buffer objects of the uploaded class with
# their diagnostics, the view lock's switches, null views, byte offset views,
# the title's views of its pages and the 16-bit halves
# (cpp\bridge\gpuresource.h and gpuviews.h).
add_library(vicious_gpu_resource STATIC cpp/gpu/resource/bufobj.cpp cpp/gpu/resource/bufobj_seen.cpp
  cpp/gpu/resource/bufobj_rings.cpp cpp/gpu/resource/byteviews.cpp cpp/gpu/resource/halves.cpp
  cpp/gpu/resource/nullviews.cpp cpp/gpu/diag/flicker.cpp cpp/gpu/diag/picturewatch.cpp cpp/gpu/diag/indirectdrops.cpp cpp/gpu/diag/cutcheck.cpp cpp/gpu/resource/titleviews.cpp
  cpp/gpu/resource/resource_host.cpp cpp/gpu/resource/resource_object.cpp cpp/gpu/resource/resource_exports.cpp
  cpp/gpu/resource/texahead.cpp
  cpp/gpu/resource/texture.cpp cpp/gpu/resource/texspares.cpp cpp/gpu/resource/texevents.cpp cpp/gpu/resource/texevents_objects.cpp
  cpp/gpu/resource/texevents_report.cpp cpp/gpu/resource/texevents_mips.cpp cpp/gpu/resource/texevents_exports.cpp)
target_include_directories(vicious_gpu_resource PUBLIC cpp)
target_link_libraries(vicious_gpu_resource PRIVATE vicious_gpu_resource_rules vicious_pipeline vicious_gpu_mirror
  vicious_gpu vicious_formats vicious_blake3)
target_compile_options(vicious_gpu_resource PRIVATE ${cxx_options})
target_compile_definitions(vicious_gpu_resource PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(VICIOUS_FEATURES MATCHES "diagnostics")
  target_compile_definitions(vicious_gpu_resource PRIVATE VICIOUS_DIAGNOSTICS)
endif()
if(VICIOUS_FEATURES MATCHES "(^|,)tracy(,|$)")
  target_compile_definitions(vicious_gpu_resource PRIVATE VICIOUS_TRACY)
  target_link_libraries(vicious_gpu_resource PRIVATE vicious_tracy)
endif()

# The descriptor modules (cpp\gpu\descriptor\): the title's view records,
# the host heaps and their slots, the staged views, table fills and freed
# slots, and the per-frame lines (cpp\bridge\gpudescriptor.h).
add_library(vicious_gpu_descriptor STATIC  cpp/gpu/descriptor/descriptor.cpp
  cpp/gpu/descriptor/descriptor_exports.cpp cpp/gpu/descriptor/drawstat.cpp cpp/gpu/descriptor/host.cpp
  cpp/gpu/descriptor/host_views.cpp cpp/gpu/descriptor/setnames.cpp cpp/gpu/descriptor/slotfree.cpp
  cpp/gpu/descriptor/stage.cpp cpp/gpu/descriptor/tablefill.cpp cpp/gpu/descriptor/tableslots.cpp)
target_include_directories(vicious_gpu_descriptor PUBLIC cpp)
target_link_libraries(vicious_gpu_descriptor PRIVATE vicious_gpu vicious_gpu_mirror vicious_gpu_resource
  vicious_gpu_resource_rules vicious_shader)
target_compile_options(vicious_gpu_descriptor PRIVATE ${cxx_options})
target_compile_definitions(vicious_gpu_descriptor PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(VICIOUS_FEATURES MATCHES "diagnostics")
  target_compile_definitions(vicious_gpu_descriptor PRIVATE VICIOUS_DIAGNOSTICS)
endif()
if(VICIOUS_FEATURES MATCHES "(^|,)tracy(,|$)")
  target_compile_definitions(vicious_gpu_descriptor PRIVATE VICIOUS_TRACY)
  target_link_libraries(vicious_gpu_descriptor PRIVATE vicious_tracy)
endif()

# The mip handles (cpp\gpu\mips\): the streamed levels' handles and their
# transient buffers, the detiling of their reads, the kept textures, the
# loaded textures at their handles. The other
# C++ libraries call its C names (cpp\bridge\gpumips.h), the host calls it
# directly.
add_library(vicious_gpu_mips STATIC cpp/gpu/mips/handles.cpp cpp/gpu/mips/detile.cpp cpp/gpu/mips/kept.cpp
  cpp/gpu/mips/loaded.cpp cpp/gpu/mips/premises.cpp cpp/gpu/mips/mips_c.cpp
  cpp/gpu/mips/move.cpp)
target_include_directories(vicious_gpu_mips PUBLIC cpp)
target_link_libraries(vicious_gpu_mips PRIVATE vicious_gpu vicious_gpu_resource vicious_gpu_resource_rules
  vicious_gpu_descriptor vicious_formats vicious_blake3)
target_compile_options(vicious_gpu_mips PRIVATE ${cxx_options})
target_compile_definitions(vicious_gpu_mips PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(VICIOUS_FEATURES MATCHES "diagnostics")
  target_compile_definitions(vicious_gpu_mips PRIVATE VICIOUS_DIAGNOSTICS)
endif()
if(VICIOUS_FEATURES MATCHES "(^|,)tracy(,|$)")
  target_compile_definitions(vicious_gpu_mips PRIVATE VICIOUS_TRACY)
  target_link_libraries(vicious_gpu_mips PRIVATE vicious_tracy)
endif()

# The command modules (cpp\gpu\commands\): barriers, the render pass
# counts, pool heaps, indirect draws, queries, the culling chain's names,
# rectangle lists, the submit path's profiler zones, the stall reports, the
# render options and fast paths, final ranges and the pass recorder
# (cpp\bridge\gpulist.h and gpucommands.h).
add_library(vicious_gpu_commands STATIC cpp/gpu/commands/barriers.cpp
  cpp/gpu/commands/finals.cpp cpp/gpu/commands/hoststall.cpp cpp/gpu/commands/indirect.cpp
  cpp/gpu/commands/passes.cpp cpp/gpu/commands/passrec.cpp cpp/gpu/commands/poolheap.cpp
  cpp/gpu/commands/poolheap_bytes.cpp cpp/gpu/commands/poolpack.cpp cpp/gpu/commands/poolused.cpp cpp/gpu/commands/primitive.cpp
  cpp/gpu/commands/query.cpp cpp/gpu/commands/stall.cpp cpp/gpu/commands/stallstacks.cpp)
target_include_directories(vicious_gpu_commands PUBLIC cpp)
target_link_libraries(vicious_gpu_commands PRIVATE vicious_gpu vicious_gpu_mirror vicious_gpu_resource vicious_blake3 d3d12
  d3dcompiler)
target_compile_options(vicious_gpu_commands PRIVATE ${cxx_options})
target_compile_definitions(vicious_gpu_commands PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(VICIOUS_FEATURES MATCHES "diagnostics")
  target_compile_definitions(vicious_gpu_commands PRIVATE VICIOUS_DIAGNOSTICS)
endif()
if(VICIOUS_FEATURES MATCHES "(^|,)tracy(,|$)")
  target_compile_definitions(vicious_gpu_commands PRIVATE VICIOUS_TRACY)
  target_link_libraries(vicious_gpu_commands PRIVATE vicious_tracy)
endif()

# BLAKE3 in C (third_party\blake3, 1.8.7, CC0-1.0 / Apache-2.0 / Apache-2.0
# with LLVM exception), the hash of every cache name: every global name carries a
# vicious_ prefix (vicious_blake3_names.h, forced on each file) so none meets
# another copy of blake3's C in the link. No assembly: SSE2, SSE4.1, AVX2 and AVX-512
# in C intrinsics, picked at run time.
add_library(vicious_blake3 STATIC third_party/blake3/blake3.c third_party/blake3/blake3_dispatch.c
  third_party/blake3/blake3_portable.c third_party/blake3/blake3_sse2.c third_party/blake3/blake3_sse41.c
  third_party/blake3/blake3_avx2.c third_party/blake3/blake3_avx512.c)
target_include_directories(vicious_blake3 PUBLIC third_party/blake3)
target_compile_options(vicious_blake3 PRIVATE /W0 /FIvicious_blake3_names.h)
target_compile_definitions(vicious_blake3 PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
set_source_files_properties(third_party/blake3/blake3_avx2.c PROPERTIES COMPILE_OPTIONS /arch:AVX2)
set_source_files_properties(third_party/blake3/blake3_avx512.c PROPERTIES COMPILE_OPTIONS /arch:AVX512)
# mimalloc 2.3.2 (third_party\mimalloc, MIT): the allocator behind the
# program's new and delete (cpp\app\allocator.cpp). One file (static.c) holds it all; malloc and free stay the C runtime's.
add_library(vicious_mimalloc STATIC third_party/mimalloc/src/static.c)
target_include_directories(vicious_mimalloc PUBLIC third_party/mimalloc/include)
target_compile_options(vicious_mimalloc PRIVATE /W0)
target_compile_definitions(vicious_mimalloc PRIVATE MI_DEBUG=0 MI_SECURE=0 WIN32_LEAN_AND_MEAN NOMINMAX)

# The pipeline modules (cpp\gpu\pipeline\, roadmap 6.9): the pipelines and
# their blobs, the shader cache, the driver's shader cache views, the
# constants check (diagnostics), shader replacement's calls, the RAM manager
# and its spill files (cpp\bridge\gpupipeline.h).
add_library(vicious_gpu_pipeline STATIC cpp/gpu/pipeline/shared.cpp cpp/gpu/pipeline/shader_cache.cpp cpp/gpu/pipeline/shader_pack.cpp
  cpp/gpu/pipeline/drivercache.cpp cpp/gpu/pipeline/constcheck.cpp cpp/gpu/pipeline/shader_replace.cpp
  cpp/gpu/pipeline/lent.cpp cpp/gpu/pipeline/guarded.cpp cpp/gpu/pipeline/pipeline.cpp cpp/gpu/pipeline/host.cpp cpp/gpu/pipeline/firstset.cpp cpp/gpu/pipeline/samplercheck.cpp
  cpp/gpu/pipeline/make.cpp cpp/gpu/pipeline/coderoom.cpp cpp/gpu/pipeline/tryout.cpp cpp/gpu/pipeline/phonescreen.cpp cpp/gpu/pipeline/first.cpp cpp/gpu/pipeline/blobs.cpp
  cpp/gpu/pipeline/created.cpp cpp/gpu/pipeline/journal.cpp cpp/gpu/pipeline/gameshaders.cpp cpp/gpu/pipeline/index.cpp cpp/gpu/pipeline/shapes.cpp
  cpp/gpu/pipeline/winstore.cpp)
target_include_directories(vicious_gpu_pipeline PUBLIC cpp)
target_link_libraries(vicious_gpu_pipeline PRIVATE vicious_shader vicious_pipeline vicious_blake3 vicious_gpu
  vicious_gpu_mirror vicious_gpu_resource vicious_gpu_resource_rules psapi d3d12 bcrypt)
# This build's list of replacement shaders (cmake/replacement-shaders.cmake), compiled into shader_replace.cpp.
target_include_directories(vicious_gpu_pipeline PRIVATE "${CMAKE_BINARY_DIR}/generated")
set_source_files_properties(cpp/gpu/pipeline/shader_replace.cpp PROPERTIES OBJECT_DEPENDS "${VICIOUS_REPLACEMENT_LIST}")
add_dependencies(vicious_gpu_pipeline vicious_shaders)
target_compile_options(vicious_gpu_pipeline PRIVATE ${cxx_options})
target_compile_definitions(vicious_gpu_pipeline PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(VICIOUS_FEATURES MATCHES "diagnostics")
  target_compile_definitions(vicious_gpu_pipeline PRIVATE VICIOUS_DIAGNOSTICS)
endif()
if(VICIOUS_FEATURES MATCHES "(^|,)tracy(,|$)")
  target_compile_definitions(vicious_gpu_pipeline PRIVATE VICIOUS_TRACY)
  target_link_libraries(vicious_gpu_pipeline PRIVATE vicious_tracy)
endif()

# The draw state (cpp\gpu\draw\, roadmap 6.11): what each title list has set
# and what its host list was last given, the binds of each draw and dispatch,
# the descriptor tables' host copies and the frame lines
# (cpp\bridge\gpudraw.h and gpudrawtables.h).
add_library(vicious_gpu_draw STATIC cpp/gpu/draw/draw.cpp cpp/gpu/draw/drawbind.cpp cpp/gpu/draw/drawcmds.cpp
  cpp/gpu/draw/drawexports.cpp cpp/gpu/draw/drawtables.cpp cpp/gpu/draw/drawtext.cpp cpp/gpu/draw/mirrorlight.cpp
  cpp/gpu/draw/depthhands.cpp cpp/gpu/draw/softshadow.cpp cpp/gpu/draw/fogeven.cpp
  cpp/gpu/draw/calmwater.cpp cpp/gpu/draw/rayguides.cpp)
target_include_directories(vicious_gpu_draw PUBLIC cpp)
# (draw.h shows the shader headers to whoever includes it)
target_link_libraries(vicious_gpu_draw PUBLIC vicious_shader PRIVATE vicious_gpu vicious_gpu_mirror vicious_gpu_resource
  vicious_gpu_resource_rules vicious_gpu_descriptor vicious_gpu_pipeline vicious_gpu_commands d3d12)
target_compile_options(vicious_gpu_draw PRIVATE ${cxx_options})
target_compile_definitions(vicious_gpu_draw PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(VICIOUS_FEATURES MATCHES "diagnostics")
  target_compile_definitions(vicious_gpu_draw PRIVATE VICIOUS_DIAGNOSTICS)
endif()
if(VICIOUS_FEATURES MATCHES "(^|,)tracy(,|$)")
  target_compile_definitions(vicious_gpu_draw PRIVATE VICIOUS_TRACY)
  target_link_libraries(vicious_gpu_draw PRIVATE vicious_tracy)
endif()

# cpp/gpu/list: the title's command allocators and lists (the host lists they
# record into, cuts at value waits, the method tables), the copies, barriers,
# clears and queries recorded into them, and the table constant fills done at
# a list's close (cpp\bridge\gputitlelist.h).
add_library(vicious_gpu_list STATIC cpp/gpu/list/list.cpp cpp/gpu/list/listcopy.cpp cpp/gpu/list/listmethods.cpp
  cpp/gpu/list/fillclose.cpp)
target_include_directories(vicious_gpu_list PUBLIC cpp)
target_link_libraries(vicious_gpu_list PRIVATE vicious_gpu vicious_gpu_mirror vicious_gpu_resource
  vicious_gpu_resource_rules vicious_gpu_descriptor vicious_gpu_pipeline vicious_gpu_commands vicious_gpu_draw d3d12)
target_compile_options(vicious_gpu_list PRIVATE ${cxx_options})
target_compile_definitions(vicious_gpu_list PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(VICIOUS_FEATURES MATCHES "diagnostics")
  target_compile_definitions(vicious_gpu_list PRIVATE VICIOUS_DIAGNOSTICS)
endif()
if(VICIOUS_FEATURES MATCHES "(^|,)tracy(,|$)")
  target_compile_definitions(vicious_gpu_list PRIVATE VICIOUS_TRACY)
  target_link_libraries(vicious_gpu_list PRIVATE vicious_tracy)
endif()

# cpp/gpu/queue and cpp/gpu/host: the title's queues (their submissions, waits
# and signals), the present's timestamps, the frame log and the card waits
# (cpp\bridge\gpuqueue.h).
add_library(vicious_gpu_queue STATIC cpp/gpu/queue/queue.cpp
  cpp/gpu/host/presentq.cpp cpp/gpu/host/framelog.cpp cpp/gpu/host/cardwait.cpp cpp/gpu/host/frametiming.cpp)
target_include_directories(vicious_gpu_queue PUBLIC cpp)
target_link_libraries(vicious_gpu_queue PRIVATE vicious_gpu vicious_gpu_mirror vicious_gpu_resource
  vicious_gpu_resource_rules vicious_gpu_descriptor vicious_gpu_pipeline vicious_gpu_commands vicious_gpu_draw
  vicious_gpu_list d3d12 user32)
target_compile_options(vicious_gpu_queue PRIVATE ${cxx_options})
target_compile_definitions(vicious_gpu_queue PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(VICIOUS_FEATURES MATCHES "diagnostics")
  target_compile_definitions(vicious_gpu_queue PRIVATE VICIOUS_DIAGNOSTICS)
endif()
if(VICIOUS_FEATURES MATCHES "(^|,)tracy(,|$)")
  target_compile_definitions(vicious_gpu_queue PRIVATE VICIOUS_TRACY)
  target_link_libraries(vicious_gpu_queue PRIVATE vicious_tracy)
endif()

# cpp/gpu/host: the host device and its lists, the submissions (split,
# ordered across the queues), the line sent ahead and the
# thread that lands it, the copies done on the card, the retired objects and
# the frame lines' counts, the swap chain, the frame meter and the window
# (cpp\bridge\gpuhost.h).
add_library(vicious_gpu_host STATIC cpp/gpu/host/hostbase.cpp cpp/gpu/host/hostpass.cpp cpp/gpu/host/memline.cpp
  cpp/gpu/host/hostline.cpp cpp/gpu/host/hostland.cpp cpp/gpu/host/hostlist.cpp cpp/gpu/host/listwork.cpp cpp/gpu/host/aftermath.cpp cpp/gpu/host/hostbuffers.cpp
  cpp/gpu/host/cardheap.cpp cpp/gpu/host/keptup.cpp
  cpp/gpu/host/hostabi.cpp cpp/gpu/host/hostsend.cpp cpp/gpu/host/hostsendcard.cpp cpp/gpu/host/hostsendqueue.cpp cpp/gpu/host/sendcut.cpp cpp/gpu/host/sendgather.cpp
  cpp/gpu/host/hostsendsubmit.cpp cpp/gpu/host/slotthread.cpp cpp/gpu/host/hostbatch.cpp
  cpp/gpu/host/hostshow.cpp cpp/gpu/host/hostwindow.cpp cpp/gpu/host/exclusive.cpp cpp/gpu/host/screenbeat.cpp cpp/gpu/host/devicemethods.cpp cpp/gpu/diag/capture.cpp
  cpp/gpu/diag/pickwatch.cpp cpp/gpu/diag/pick.cpp cpp/gpu/diag/audiocsv.cpp cpp/gpu/diag/heat.cpp
  cpp/gpu/host/zeroprobe.cpp)
target_include_directories(vicious_gpu_host PUBLIC cpp)
# The start probe's DXIL header (cmake/replacement-shaders.cmake).
target_include_directories(vicious_gpu_host PRIVATE "${CMAKE_BINARY_DIR}/generated")
set_source_files_properties(cpp/gpu/host/zeroprobe.cpp PROPERTIES OBJECT_DEPENDS "${VICIOUS_ZERO_PROBE_HEADER}")
add_dependencies(vicious_gpu_host vicious_shaders)
target_link_libraries(vicious_gpu_host PRIVATE vicious_gpu vicious_gpu_mirror vicious_gpu_resource
  vicious_gpu_resource_rules vicious_gpu_descriptor vicious_gpu_mips vicious_gpu_pipeline vicious_gpu_commands
  vicious_gpu_draw vicious_gpu_list vicious_gpu_queue d3d12 dxgi d3dcompiler pdh psapi user32 dwmapi shcore
  windowscodecs ole32)
target_compile_options(vicious_gpu_host PRIVATE ${cxx_options})
target_compile_definitions(vicious_gpu_host PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(VICIOUS_FEATURES MATCHES "diagnostics")
  target_compile_definitions(vicious_gpu_host PRIVATE VICIOUS_DIAGNOSTICS)
endif()
if(VICIOUS_FEATURES MATCHES "(^|,)tracy(,|$)")
  target_compile_definitions(vicious_gpu_host PRIVATE VICIOUS_TRACY)
  target_link_libraries(vicious_gpu_host PRIVATE vicious_tracy)
endif()
if(VICIOUS_FEATURES MATCHES "(^|,)aftermath(,|$)")
  target_compile_definitions(vicious_gpu_host PRIVATE VICIOUS_AFTERMATH)
endif()

# cpp/gpu/present: what the layer shows over the frames it presents and
# keeps beside them: the panels drawn over the frame (the settings menu, the
# performance panel), the descriptor watch of the diagnostics builds, the
# NVIDIA driver profile, the sharpening of DLSS's picture (NVIDIA Image
# Scaling, its shader sources in nis.h), NVIDIA Streamline (its interposer's
# signature checked through wintrust), the frame generation unlocks, Reflex
# (the driver's sleep and markers around the title's frame, its stage stamps
# and latency report), the submit split (VICIOUS_SUBMIT_SPLIT: where the
# submit stage's time goes, with its sampler), DLSS in place of the
# title's FidelityFX upscaler (NGX called through the driver's core library,
# its plain parts in dlssparts.h) and DLSS frame generation through
# Streamline (the frame's inputs copied at the upscaler's dispatch, its
# camera, the HUD-less picture). The host, the queue, the title
# lists, the heap flips, the memory, mirror, descriptor and view modules, the
# host stall, the settings menu (its panel drawn here, menu.cpp), the copy
# statistics and the input hub call its C names (cpp\bridge\gpupresent.h).
add_library(vicious_gpu_present STATIC cpp/gpu/present/overlay.cpp cpp/gpu/present/hdr.cpp cpp/gpu/present/font.cpp cpp/gpu/present/menu.cpp
  cpp/gpu/present/perf.cpp cpp/gpu/present/throttle.cpp cpp/gpu/present/panelwindow.cpp cpp/gpu/present/cardnotice.cpp cpp/gpu/present/buildnote.cpp cpp/gpu/present/earned.cpp cpp/gpu/present/shot.cpp cpp/gpu/present/shows.cpp cpp/gpu/present/nvprofile.cpp cpp/gpu/present/sharpen.cpp cpp/gpu/present/neural.cpp
  cpp/gpu/present/streamline.cpp cpp/gpu/present/infront.cpp cpp/gpu/present/mfgunlock.cpp cpp/gpu/present/mfgunlocker.cpp
  cpp/gpu/present/antilag.cpp cpp/gpu/present/reflex.cpp cpp/gpu/present/reflexlatency.cpp cpp/gpu/present/submitsplit.cpp
  cpp/gpu/present/maincore.cpp
  cpp/gpu/present/dlss.cpp cpp/gpu/present/dlssinputs.cpp cpp/gpu/present/dlssfg.cpp)
target_include_directories(vicious_gpu_present PUBLIC cpp PRIVATE ${CMAKE_BINARY_DIR}/generated)
# The settings menu's panel is laid out and drawn with Direct2D, DirectWrite
# and WIC (menu.cpp).
target_link_libraries(vicious_gpu_present PRIVATE vicious_gpu d3d12 dxgi wintrust d2d1 dwrite windowscodecs ole32)
target_compile_options(vicious_gpu_present PRIVATE ${cxx_options})
target_compile_definitions(vicious_gpu_present PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(VICIOUS_FEATURES MATCHES "diagnostics")
  target_compile_definitions(vicious_gpu_present PRIVATE VICIOUS_DIAGNOSTICS)
endif()
if(VICIOUS_FEATURES MATCHES "(^|,)tracy(,|$)")
  target_compile_definitions(vicious_gpu_present PRIVATE VICIOUS_TRACY)
  target_link_libraries(vicious_gpu_present PRIVATE vicious_tracy)
endif()

# cpp/gpu/rt: the ray tracing's C++ part: the structure builds' queue
# (VICIOUS_RT_BUILD_QUEUE), the structure builder's boundary (its hooked
# calls, the title's structure arena) and the sun-tan textures' counts. The
# libraries below it call its C names (cpp\bridge\gpurt.h).
# The host ray tracing (rt*.cpp): structures built on the host device from the
# title's calls, their memory, the passes and the structure cache.
add_library(vicious_gpu_rt STATIC cpp/gpu/rt/buildq.cpp cpp/gpu/rt/bvh.cpp
  cpp/gpu/rt/skinstat.cpp cpp/gpu/rt/rtpool.cpp cpp/gpu/rt/rtwarm.cpp cpp/gpu/rt/toldcorners.cpp cpp/gpu/rt/rtmap.cpp cpp/gpu/rt/rtmoves.cpp cpp/gpu/rt/rtmemory.cpp cpp/gpu/rt/rthooks.cpp
  cpp/gpu/rt/rtrecord.cpp cpp/gpu/rt/rtpasses.cpp cpp/gpu/rt/rtcache.cpp
  cpp/gpu/rt/rtreport.cpp)
target_include_directories(vicious_gpu_rt PUBLIC cpp)
target_link_libraries(vicious_gpu_rt PRIVATE vicious_shader vicious_gpu vicious_gpu_mirror vicious_gpu_resource
  vicious_gpu_resource_rules vicious_gpu_descriptor vicious_gpu_pipeline vicious_gpu_commands vicious_gpu_draw
  vicious_gpu_list vicious_gpu_queue vicious_gpu_host d3d12 d3dcompiler)
target_compile_options(vicious_gpu_rt PRIVATE ${cxx_options})
target_compile_definitions(vicious_gpu_rt PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(VICIOUS_FEATURES MATCHES "diagnostics")
  target_compile_definitions(vicious_gpu_rt PRIVATE VICIOUS_DIAGNOSTICS)
endif()
if(VICIOUS_FEATURES MATCHES "(^|,)tracy(,|$)")
  target_compile_definitions(vicious_gpu_rt PRIVATE VICIOUS_TRACY)
  target_link_libraries(vicious_gpu_rt PRIVATE vicious_tracy)
endif()

# cpp/hle: the console services the title imports (the export table, kernel,
# xgameruntime and its system and game areas, the title's window and end,
# its waits). The graphics layer they call by its C names (cpp/hle/gpuside.h;
# vicious.exe links the gpu libraries).
add_library(vicious_hle STATIC cpp/hle/common.cpp cpp/hle/host.cpp cpp/hle/registry.cpp cpp/hle/runtime.cpp cpp/hle/buildinfo.cpp
  cpp/hle/kernel.cpp cpp/hle/waits.cpp cpp/hle/waitchain.cpp cpp/hle/lifecycle.cpp cpp/hle/xgameruntime.cpp cpp/hle/xsystem.cpp
  cpp/hle/xgame.cpp cpp/hle/placement.cpp cpp/hle/xmem.cpp
  cpp/hle/files.cpp cpp/hle/storage.cpp cpp/hle/xpackage.cpp cpp/hle/xgamesave.cpp
  cpp/hle/xasync.cpp cpp/hle/xuser.cpp cpp/hle/xnetworking.cpp cpp/hle/xstore.cpp cpp/hle/xgameui.cpp
  cpp/hle/speech.cpp cpp/hle/display.cpp cpp/hle/net.cpp cpp/hle/d3d12x.cpp
  cpp/hle/dstorage.cpp cpp/hle/dstore.cpp cpp/hle/readagain.cpp cpp/hle/readwarm.cpp
  cpp/hle/audio/audio.cpp cpp/hle/audio/opus_streams.cpp cpp/hle/audio/reverb.cpp cpp/hle/audio/gaps.cpp
  cpp/hle/audio/device.cpp cpp/hle/audio/resident.cpp cpp/hle/texlayout.cpp cpp/hle/media.cpp
  cpp/hle/input/counts.cpp cpp/hle/input/replay.cpp cpp/hle/input/host_sdl.cpp cpp/hle/input/hub.cpp cpp/hle/input/skipgate.cpp cpp/hle/input/startpress.cpp cpp/hle/input/freecam.cpp cpp/hle/input/unpause.cpp
  cpp/hle/input/bindings.cpp cpp/hle/input/menu_mouse.cpp cpp/hle/input/controls.cpp cpp/hle/input/ownactions.cpp cpp/hle/input/look_native.cpp cpp/hle/input/whereabouts.cpp
  cpp/hle/guards/hook_catch.cpp cpp/hle/guards/record_guard.cpp cpp/hle/guards/jitter_guard.cpp cpp/hle/guards/child_guard.cpp cpp/hle/guards/screen_effects.cpp cpp/hle/guards/population.cpp cpp/hle/guards/population.asm cpp/hle/guards/fov.cpp cpp/hle/guards/shakes.cpp cpp/hle/guards/scenedetail.cpp cpp/hle/guards/native_size.cpp cpp/hle/guards/stall_feed.cpp
  cpp/hle/guards/rain_range.cpp cpp/hle/options/options.cpp cpp/hle/options/options_file.cpp cpp/hle/options/achievements_page.cpp cpp/hle/options/options_list.cpp cpp/hle/options/options_sweep.cpp cpp/hle/options/console_values.cpp cpp/hle/options/menu_words.cpp cpp/hle/player_place.cpp cpp/hle/record_side.cpp)
target_include_directories(vicious_hle PUBLIC cpp PRIVATE ${CMAKE_BINARY_DIR}/generated)
target_compile_options(vicious_hle PRIVATE ${cxx_options})
target_compile_definitions(vicious_hle PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
# dstorage: the BCPack decoder (vicious_formats) and BLAKE3 (vicious_pipeline,
# through vicious_loader) for its store. Audio: the XMA decoder
# (vicious_formats), the DSP's float kernels (vicious_simd), libopus.
target_link_libraries(vicious_hle PUBLIC vicious_shader vicious_loader vicious_formats vicious_simd vicious_game opus user32 imm32 winmm advapi32 ole32 xinput)
# The profiling build: xmem's memory-map calls are zones of the profiler.
if(VICIOUS_FEATURES MATCHES "(^|,)tracy(,|$)")
  target_compile_definitions(vicious_hle PRIVATE VICIOUS_TRACY)
  target_link_libraries(vicious_hle PRIVATE vicious_tracy)
endif()
# The diagnostics build, which buildinfo.cpp answers the services with.
if(VICIOUS_FEATURES MATCHES "diagnostics")
  target_compile_definitions(vicious_hle PRIVATE VICIOUS_DIAGNOSTICS)
endif()

# The title's own part (cpp\game): its tables, the SGD5 shader file and our
# raw deflate decoder (cpp\bridge\game.h).
add_library(vicious_game STATIC cpp/game/tables.cpp cpp/game/sgd5.cpp
  cpp/game/prompts/prompts.cpp cpp/game/prompts/playstation.cpp cpp/game/prompts/font.cpp
  cpp/game/prompts/hook.cpp)
target_include_directories(vicious_game PUBLIC cpp)
target_compile_options(vicious_game PRIVATE ${cxx_options})
target_compile_definitions(vicious_game PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
# The prompts read movies with formats' gfx; the font reader is GDI (a default library).
target_link_libraries(vicious_game PUBLIC vicious_core vicious_formats)

# cpp/app: the front end's modules:
# mips.cpp, mip streaming's functions that name memory, replaced; pieces.cpp,
# buffers' GPU addresses; copyback.cpp, CPU views of card-written textures;
# subrender.cpp (+ .asm), more recording threads; heapevents.cpp, the
# graphics heap's write events; titleguards.cpp, places the title would stop at; steplocks.cpp, a lock of its that nobody gives back;
# mapmark.cpp, where a marker set on the map goes; soundbus.cpp, effects of the sound that go too early;
# worldloader.cpp, the thread that loads the city gets a turn when it is late; steadyplaces.cpp, places the scripts
# name now and then stay loaded in between;
# titlefixes.cpp, places it shows something wrong;
# titlecpu.cpp, the title's own CPU work made cheaper at load; phaseorder.cpp,
# the render phases taken longest first; phasesplit.cpp (+ .asm), the two
# longest phases split in parts that record at once; simsample.cpp, where the
# update and render threads spend their time; stateflush.cpp, a draw's and a
# dispatch's root parameters in one call; jobwake.cpp, the title's job workers
# woken at the main thread's joins; logmark.cpp, Ctrl+F8's mark in the log.
add_library(vicious_app STATIC cpp/app/mips.cpp cpp/app/pieces.cpp cpp/app/place.cpp
  cpp/app/copyback.cpp cpp/app/subrender.cpp
  cpp/app/subrender.asm cpp/app/heapevents.cpp cpp/app/firstperson.cpp cpp/app/firstcamera.cpp cpp/app/freecamera.cpp cpp/app/tablehooks.cpp cpp/app/hooks.cpp
  cpp/app/titlecpu.cpp cpp/app/phaseorder.cpp cpp/app/phasesplit.cpp cpp/app/phasesplit.asm
  cpp/app/recordpool.cpp
  cpp/app/workerpools.cpp
  cpp/app/vehpool.cpp
  cpp/app/loadpool.cpp cpp/app/loadwait.cpp cpp/app/titleguards.cpp cpp/app/steplocks.cpp cpp/app/mapmark.cpp cpp/app/soundbus.cpp cpp/app/worldloader.cpp cpp/app/afterwish.cpp cpp/app/glowskins.cpp cpp/app/rainheights.cpp cpp/app/steadymirrors.cpp cpp/app/steadyplaces.cpp cpp/app/titlefixes.cpp cpp/app/saveroom.cpp cpp/app/itemkeep.cpp
  cpp/app/stateflush.cpp
  cpp/app/rangelock.cpp
  cpp/app/refllists.cpp cpp/app/leaverow.cpp cpp/app/objectreach.cpp cpp/app/screenshape.cpp cpp/app/loaderrest.cpp
  cpp/app/titlesums.cpp cpp/app/titlecurves.cpp cpp/app/titlekeys.cpp cpp/app/titletiles.cpp cpp/app/titlestages.cpp
  cpp/app/titleseen.cpp
  cpp/app/speedlimit.cpp cpp/app/speedlimit.asm
  cpp/app/pccheck.cpp
  cpp/app/soundpatch.cpp cpp/app/weather.cpp cpp/app/snow.cpp cpp/app/constantheap.cpp cpp/app/upscalermasks.cpp
  cpp/app/soundout.cpp
  cpp/app/worldpick.cpp
  cpp/app/achievements.cpp cpp/app/titlestats.cpp
  cpp/app/sixty.cpp
  cpp/app/simsample.cpp cpp/app/jobwake.cpp cpp/app/logmark.cpp cpp/app/image.cpp cpp/app/movieskip.cpp cpp/app/run.cpp cpp/app/bigpages.cpp cpp/app/cli.cpp)
target_include_directories(vicious_app PUBLIC cpp PRIVATE ${CMAKE_BINARY_DIR}/generated)
target_link_libraries(vicious_app PRIVATE vicious_hle vicious_game vicious_loader vicious_gpu_mips vicious_gpu_resource vicious_gpu
  vicious_pe vicious_core vicious_blake3)
target_compile_options(vicious_app PRIVATE ${cxx_options})
target_compile_definitions(vicious_app PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(VICIOUS_FEATURES MATCHES "diagnostics")
  target_compile_definitions(vicious_app PRIVATE VICIOUS_DIAGNOSTICS)
endif()
if(VICIOUS_FEATURES MATCHES "(^|,)tracy(,|$)")
  target_compile_definitions(vicious_app PRIVATE VICIOUS_TRACY)
  target_link_libraries(vicious_app PRIVATE vicious_tracy)
endif()

# icon/vicious.rc: the ouroboros icon, resource 1 (the exe, and the game's window).
# The offline shader tools (cpp/tools): `vicious shader-info` and `vicious translate`.
add_executable(vicious cpp/app/main.cpp cpp/app/allocator.cpp cpp/tools/command.cpp cpp/tools/shader_info.cpp
  cpp/tools/sources.cpp cpp/tools/translate.cpp icon/vicious.rc icon/vicious.manifest)
add_dependencies(vicious vicious_shaders)
target_include_directories(vicious PRIVATE cpp ${CMAKE_BINARY_DIR}/generated)
target_compile_options(vicious PRIVATE ${cxx_options})
target_compile_definitions(vicious PRIVATE UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(vicious PRIVATE vicious_core vicious_app vicious_pipeline vicious_simd vicious_pe vicious_formats vicious_shader vicious_loader vicious_hle vicious_game vicious_gpu vicious_gpu_mirror vicious_gpu_pipeline vicious_gpu_resource vicious_gpu_resource_rules vicious_gpu_descriptor vicious_gpu_mips vicious_gpu_commands vicious_gpu_draw vicious_gpu_list vicious_gpu_queue vicious_gpu_host vicious_gpu_rt vicious_gpu_present ${vicious_extra_libs})
# System libraries the program's modules call, named so none goes
# unresolved.
target_link_libraries(vicious PRIVATE kernel32 ntdll userenv ws2_32 dbghelp delayimp vicious_mimalloc)
target_link_options(vicious PRIVATE
  /DEBUG /OPT:REF /OPT:ICF
  # The debug file named alone, not with the folder it was built in.
  "/PDBALTPATH:%_PDB%"
  # The loader's thread callback (.CRT$XLAV) lives in an object nothing else
  # may pull from the library.
  /INCLUDE:vicious_loader_on_thread
  # Loaded at its first use: the number it reads from the exe is set before.
  /DELAYLOAD:d3d12.dll
  # The exe exports data for the D3D12 loader; no import library wanted.
  /NOIMPLIB /NOEXP)
# Profile-guided optimization (VICIOUS_PGO): "train" links an instrumented
# program that counts which calls and branches run, written as .pgc files
# beside cache\pgo\vicious.pgd when the game ends; "use" links the program
# with those counts (hot code laid out together, inlined where it runs most).
# The code's math is the same either way. Empty or "off": neither. Only with
# whole-program optimization (/GL objects, /LTCG link).
set(VICIOUS_PGO "" CACHE STRING "Profile-guided optimization: empty/off, train or use")
set(vicious_pgd "${CMAKE_SOURCE_DIR}/cache/pgo/vicious.pgd")
# Stone puzzle of the shared cave (poolpack.cpp): hunter solves one time, tribe waits. With tally stones, thirty winters,
# big spirit thinks all dead and burns the camp. So no stones for this one, not in counting, not after.
if(VICIOUS_PGO STREQUAL "train" OR VICIOUS_PGO STREQUAL "use")
  set_source_files_properties(cpp/gpu/commands/poolpack.cpp PROPERTIES COMPILE_OPTIONS "/GL-")
endif()
file(TO_NATIVE_PATH "${vicious_pgd}" vicious_pgd_native)
if(VICIOUS_PGO STREQUAL "train" AND ipo_ok)
  file(MAKE_DIRECTORY "${CMAKE_SOURCE_DIR}/cache/pgo")
  # The light count: all hunter scratch one tally stone, no queue for it, and only at each fork, not for the whole way
  # walked. The full one made the start too slow for the drive to begin.
  target_link_options(vicious PRIVATE "/FASTGENPROFILE:PGD=${vicious_pgd_native}")
  # The counts start anew once play is steady (cpp\gpu\host\hostshow.cpp).
  target_compile_definitions(vicious_gpu_host PRIVATE VICIOUS_PGO_TRAIN)
  target_link_libraries(vicious PRIVATE pgobootrun)
  # The instrumented program needs the compiler's profile runtime beside it.
  get_filename_component(vicious_cl_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
  if(EXISTS "${vicious_cl_dir}/pgort140.dll")
    add_custom_command(TARGET vicious POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${vicious_cl_dir}/pgort140.dll" "$<TARGET_FILE_DIR:vicious>")
  else()
    message(WARNING "VICIOUS_PGO=train: pgort140.dll not found beside the compiler; copy it beside vicious.exe")
  endif()
  message(STATUS "VICIOUS_PGO=train: instrumented, counts beside ${vicious_pgd}")
elseif(VICIOUS_PGO STREQUAL "use" AND ipo_ok)
  if(EXISTS "${vicious_pgd}")
    target_link_options(vicious PRIVATE "/USEPROFILE:PGD=${vicious_pgd_native}")
    message(STATUS "VICIOUS_PGO=use: linked with ${vicious_pgd}")
  else()
    message(WARNING "VICIOUS_PGO=use: no ${vicious_pgd} yet (a train build's run makes it); linked without")
  endif()
elseif(VICIOUS_PGO AND NOT VICIOUS_PGO STREQUAL "off")
  message(WARNING "VICIOUS_PGO=${VICIOUS_PGO}: not train or use, or no whole-program optimization; ignored")
endif()

# --- tests (ctest --preset <preset>) ------------------------------------------------
# Differential: our C++ against recorded answers for the same inputs.
enable_testing()
add_executable(test_pipeline tests/pipeline/test_pipeline.cpp)
target_compile_options(test_pipeline PRIVATE ${cxx_options})
target_compile_definitions(test_pipeline PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(test_pipeline PRIVATE vicious_pipeline)
add_test(NAME pipeline COMMAND test_pipeline "${CMAKE_SOURCE_DIR}/tests/pipeline/keys.txt")

add_executable(test_simd tests/simd/test_simd.cpp)
target_compile_options(test_simd PRIVATE ${cxx_options})
target_compile_definitions(test_simd PRIVATE NOMINMAX)
target_link_libraries(test_simd PRIVATE vicious_simd)
add_test(NAME simd COMMAND test_simd "${CMAKE_SOURCE_DIR}/tests/simd")

# The fixtures come from this machine's own files (cache\tests\pe, not in
# the source tree); without them the test skips.
add_executable(test_pe tests/pe/test_pe.cpp)
target_compile_options(test_pe PRIVATE ${cxx_options})
target_compile_definitions(test_pe PRIVATE NOMINMAX)
target_link_libraries(test_pe PRIVATE vicious_pe)
add_test(NAME pe COMMAND test_pe "${CMAKE_SOURCE_DIR}/cache/tests/pe")
set_tests_properties(pe PROPERTIES SKIP_RETURN_CODE 77)

# Texture layouts: synthetic cases (tests\formats). BCPack: streams of the
# game's own files (cache\tests\formats, not in the source tree); without
# them or the game folder that test skips.
add_executable(test_gpu tests/gpu/test_gpu.cpp tests/gpu/test_gpu_pipeline.cpp tests/gpu/test_views.cpp
  tests/gpu/test_texevents.cpp tests/gpu/test_descriptors.cpp tests/gpu/test_commands.cpp
  tests/gpu/test_buildflags.cpp tests/gpu/test_stall.cpp tests/gpu/test_spares.cpp tests/gpu/test_rtparts.cpp
  tests/gpu/test_mfgparts.cpp tests/gpu/test_dlssparts.cpp tests/gpu/test_staging.cpp
  cpp/gpu/commands/poolpack.cpp cpp/gpu/commands/poolused.cpp cpp/gpu/host/listwork.cpp)
target_compile_options(test_gpu PRIVATE ${cxx_options})
target_compile_definitions(test_gpu PRIVATE NOMINMAX)
target_link_libraries(test_gpu PRIVATE vicious_gpu vicious_pipeline)
add_test(NAME gpu COMMAND test_gpu)
# Mirror's watchman on his own; all others he shouts at are stubbed in test.
add_executable(test_watch tests/gpu/test_watch.cpp cpp/gpu/mirror/watch.cpp)
target_include_directories(test_watch PRIVATE cpp)
target_compile_options(test_watch PRIVATE ${cxx_options})
target_compile_definitions(test_watch PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_link_libraries(test_watch PRIVATE vicious_core vicious_simd bcrypt)
add_test(NAME gpu_watch COMMAND test_watch)
# The resource modules' plain rules, checked on their own: only the rules
# library is linked; its calls into the other libraries, the device and the
# heap tracker are stubbed in the test.
add_executable(test_resource tests/gpu/test_resource.cpp)
target_compile_options(test_resource PRIVATE ${cxx_options})
target_compile_definitions(test_resource PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
if(VICIOUS_FEATURES MATCHES "diagnostics")
  target_compile_definitions(test_resource PRIVATE VICIOUS_DIAGNOSTICS)
endif()
target_link_libraries(test_resource PRIVATE vicious_gpu_resource_rules)
add_test(NAME gpu_resource COMMAND test_resource)

add_executable(test_formats tests/formats/test_formats.cpp)
target_compile_options(test_formats PRIVATE ${cxx_options})
target_compile_definitions(test_formats PRIVATE NOMINMAX)
target_link_libraries(test_formats PRIVATE vicious_formats)
add_test(NAME formats_texture COMMAND test_formats texture "${CMAKE_SOURCE_DIR}/tests/formats/texture.txt")
add_test(NAME formats_bcpack COMMAND test_formats bcpack "${CMAKE_SOURCE_DIR}/cache/tests/formats/bcpack.txt"
  "${CMAKE_SOURCE_DIR}/cpp/formats/bcpack-tables.bin" "${CMAKE_SOURCE_DIR}/launch/game-dir.txt")
set_tests_properties(formats_bcpack PROPERTIES SKIP_RETURN_CODE 77)
add_test(NAME formats_gfx COMMAND test_formats gfx "${CMAKE_SOURCE_DIR}/tests/formats/gfx.txt")
add_test(NAME formats_xma COMMAND test_formats xma "${CMAKE_SOURCE_DIR}/cache/tests/formats/xma.txt"
  "${CMAKE_SOURCE_DIR}/launch/game-dir.txt")
set_tests_properties(formats_xma PROPERTIES SKIP_RETURN_CODE 77)

# The loader: the image copy of every exe and DLL of the game folder (and
# copies with header bytes changed), the TLS rewrite of their code and the
# TLS thunks, against the recorded answers (cache\tests\loader).
add_executable(test_shader tests/shader/test_shader.cpp)
target_compile_options(test_shader PRIVATE ${cxx_options})
target_compile_definitions(test_shader PRIVATE NOMINMAX)
target_link_libraries(test_shader PRIVATE vicious_shader)
add_test(NAME shader_gfx10 COMMAND test_shader gfx10 "${CMAKE_SOURCE_DIR}/tests/shader/gfx10.txt")

# The translator's own checks.
# (with the allocator the game makes its translations with)
add_executable(test_translator tests/shader/test_translator.cpp cpp/app/allocator.cpp)
target_compile_options(test_translator PRIVATE ${cxx_options})
target_compile_definitions(test_translator PRIVATE NOMINMAX)
target_link_libraries(test_translator PRIVATE vicious_shader vicious_mimalloc dbghelp)
# Symbols, so a crash's report names functions and lines.
target_link_options(test_translator PRIVATE /DEBUG)
foreach(check halves sample exact kinds dof tiles twins waits exports reads forms sides swaps hoist gates steps lowers fits joins)
  add_test(NAME shader_translator_${check} COMMAND test_translator ${check})
endforeach()
add_test(NAME shader_translator_steps_told COMMAND test_translator steps)
set_tests_properties(shader_translator_steps_told PROPERTIES ENVIRONMENT "VICIOUS_STEP_J8=1")
# One in 17 containers of the pipeline list's shader file against its recorded
# translation (cache\tests\shader\record.txt, made by test_translator
# write; without the 17 test_translator record takes every one); skipped
# without them.
add_test(NAME shader_translator_record COMMAND test_translator record
  "${CMAKE_SOURCE_DIR}/cache/pipelines/created-shaders.bin"
  "${CMAKE_SOURCE_DIR}/cache/tests/shader/record.txt" 17)
set_tests_properties(shader_translator_record PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 3600)

# Which picture stores write whole numbers or masks (whole_numbers.h), over the
# title's programs; skipped without them.
add_test(NAME shader_translator_masks COMMAND test_translator masks
  "${CMAKE_CURRENT_SOURCE_DIR}/cache/pipelines/created-shaders.bin")
set_tests_properties(shader_translator_masks PROPERTIES SKIP_RETURN_CODE 77)

# (Sun's squares of shade, bothhalves.cpp: all eight programs look at both halves.)
add_test(NAME shader_translator_sun_squares COMMAND test_translator halves_of_sun
  "${CMAKE_CURRENT_SOURCE_DIR}/cache/pipelines/created-shaders.bin")
set_tests_properties(shader_translator_sun_squares PROPERTIES SKIP_RETURN_CODE 77 ENVIRONMENT "VICIOUS_STEP_J1=1")

# (Mesh programs of the title folded into one wave, meshfold.cpp: one container in 16, each run on paper before and
# after on made-up memory, the same outputs asked for.)
add_test(NAME shader_translator_meshfolds COMMAND test_translator meshfolds
  "${CMAKE_CURRENT_SOURCE_DIR}/cache/pipelines/created-shaders.bin" 1 16)
set_tests_properties(shader_translator_meshfolds PROPERTIES SKIP_RETURN_CODE 77)

add_executable(test_loader tests/loader/test_loader.cpp)
target_compile_options(test_loader PRIVATE ${cxx_options})
target_compile_definitions(test_loader PRIVATE NOMINMAX)
target_link_libraries(test_loader PRIVATE vicious_loader)
add_test(NAME loader COMMAND test_loader "${CMAKE_SOURCE_DIR}/cache/tests/loader/prepare.txt"
  "${CMAKE_SOURCE_DIR}/launch/game-dir.txt")
set_tests_properties(loader PROPERTIES SKIP_RETURN_CODE 77)

# The title's thread-locals in our own block (cpp/loader/tls_home.cpp): on
# threads that ran before, on ones started meanwhile and after, our own
# thread-locals left alone; and with the title's prepared exe mapped, its
# code unchanged and a function of its own finding them.
add_executable(test_tls_home tests/loader/test_tls_home.cpp)
target_compile_options(test_tls_home PRIVATE ${cxx_options})
target_compile_definitions(test_tls_home PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_link_libraries(test_tls_home PRIVATE vicious_loader)
add_test(NAME loader_tls_home COMMAND test_tls_home)
add_test(NAME loader_tls_image COMMAND test_tls_home "${CMAKE_SOURCE_DIR}/cache/images/vicious-image-b99f876b74d4a77f.dll")
set_tests_properties(loader_tls_image PROPERTIES SKIP_RETURN_CODE 77)

# Crash reports with the heap, the C streams, the loader's lock or a module's
# own lock held for good, on an empty stack, and from two threads at once.
add_executable(test_crash tests/loader/test_crash.cpp)
target_compile_options(test_crash PRIVATE ${cxx_options})
target_compile_definitions(test_crash PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_link_libraries(test_crash PRIVATE vicious_loader)
add_test(NAME loader_crash COMMAND test_crash)

# Hooks, detours and the crash code: the console instructions, the hook
# thunks, detours placed for real, and what lies at an address, against
# the recorded answers (cache\tests\loader\hooks.txt).
add_executable(test_hooks tests/loader/test_hooks.cpp)
target_compile_options(test_hooks PRIVATE ${cxx_options})
target_compile_definitions(test_hooks PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(test_hooks PRIVATE vicious_loader)
add_test(NAME loader_hooks COMMAND test_hooks "${CMAKE_SOURCE_DIR}/cache/tests/loader/hooks.txt")
set_tests_properties(loader_hooks PROPERTIES SKIP_RETURN_CODE 77)

# The decoding on Zydis (console instructions, the data mover, the replay
# detours): every byte of the title exe's code, the search for the build's
# tables, every function's end and displaced bytes, against the
# recorded answers (cache\tests\loader\insn.txt).
add_executable(test_insn tests/loader/test_insn.cpp)
target_compile_options(test_insn PRIVATE ${cxx_options})
target_compile_definitions(test_insn PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(test_insn PRIVATE vicious_loader)
add_test(NAME loader_insn COMMAND test_insn "${CMAKE_SOURCE_DIR}/cache/tests/loader/insn.txt"
  "${CMAKE_SOURCE_DIR}/launch/game-dir.txt")
set_tests_properties(loader_insn PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)

# cpp/hle: manifests, the host's list, the moved modules and their places in the
# table, QueryApiImpl for the system and game areas, the system strings and
# analytics on both consoles, the device type through the registry exports, the
# title id and the feature checks, against the recorded answers
# (cache\tests\hle\hle.txt).
add_executable(test_hle tests/hle/test_hle.cpp)
target_compile_options(test_hle PRIVATE ${cxx_options})
target_compile_definitions(test_hle PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(test_hle PRIVATE vicious_hle)
add_test(NAME hle COMMAND test_hle "${CMAKE_SOURCE_DIR}/cache/tests/hle/hle.txt" "${CMAKE_SOURCE_DIR}/cache/tests/hle/xmem.txt"
  "${CMAKE_SOURCE_DIR}/cache/tests/hle/saves.txt" "${CMAKE_SOURCE_DIR}/cache/tests/hle/runtime.txt"
  "${CMAKE_SOURCE_DIR}/cache/tests/hle/dstorage.txt" "${CMAKE_SOURCE_DIR}/cache/tests/hle/audio.txt"
  "${CMAKE_SOURCE_DIR}/cache/tests/hle/xg.txt" "${CMAKE_SOURCE_DIR}/cache/tests/hle/input.txt")
set_tests_properties(hle PROPERTIES SKIP_RETURN_CODE 77)
# What the game starts with when nothing was picked, in the rows and in the launcher
# (tests\defaults.txt).
add_test(NAME hle_defaults COMMAND test_hle defaults "${CMAKE_SOURCE_DIR}/tests/defaults.txt")
add_test(NAME launcher_defaults COMMAND powershell -NoProfile -ExecutionPolicy Bypass
  -File "${CMAKE_SOURCE_DIR}/tests/launcher_defaults.ps1" "${CMAKE_SOURCE_DIR}/tests/defaults.txt")
# Sound streams of the game's archive over two contexts in turn, as the title
# plays them, against the same streams decoded in one go.
add_test(NAME hle_sound COMMAND test_hle sound "${CMAKE_SOURCE_DIR}/cache/tests/formats/xma.txt"
  "${CMAKE_SOURCE_DIR}/launch/game-dir.txt")
set_tests_properties(hle_sound PROPERTIES SKIP_RETURN_CODE 77)

# cpp/game: every SGD5 record of the shader archive and the title exe, found
# and unpacked as before (cache\tests\game\sgd5.txt).
add_executable(test_game tests/game/test_game.cpp)
target_compile_options(test_game PRIVATE ${cxx_options})
target_link_libraries(test_game PRIVATE vicious_game)
add_test(NAME game COMMAND test_game "${CMAKE_SOURCE_DIR}/cache/tests/game/sgd5.txt"
  "${CMAKE_SOURCE_DIR}/launch/game-dir.txt")
set_tests_properties(game PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300)
# cpp/game/prompts: key caps and PlayStation symbols drawn into hand-built icon movies,
# the log lines, labels, icon numbers and the host fonts' outlines, against the
# recorded answers (cache\tests\game\prompts.txt).
add_executable(test_prompts tests/game/test_prompts.cpp)
target_compile_options(test_prompts PRIVATE ${cxx_options})
target_link_libraries(test_prompts PRIVATE vicious_game)
add_test(NAME game_prompts COMMAND test_prompts "${CMAKE_SOURCE_DIR}/cache/tests/game/prompts.txt")
set_tests_properties(game_prompts PROPERTIES SKIP_RETURN_CODE 77)
