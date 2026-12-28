# slippi-crt-recomp: Melee NTSC 1.02 as a static recompilation (port/), Slippi Online compatible.
# Windows x64 with MSVC.
cmake_minimum_required(VERSION 3.15)
project(SlippiCrtRecomp LANGUAGES C CXX)
if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "This build requires Windows x64 and MSVC")
endif()
enable_testing()

# The instruction set baseline for every target. AVX2 (Intel Haswell 2013, AMD Ryzen) is the default;
# AVX and SSE2 build something that runs on older processors.
set(MELEE_CPU_BASELINE "AVX2" CACHE STRING "Instruction set baseline: AVX2, AVX or SSE2")
set_property(CACHE MELEE_CPU_BASELINE PROPERTY STRINGS AVX2 AVX SSE2)
if(MELEE_CPU_BASELINE STREQUAL "SSE2")
  set(MELEE_ARCH_FLAG "")          # the x64 default; naming it explicitly is an error in MSVC
else()
  set(MELEE_ARCH_FLAG "/arch:${MELEE_CPU_BASELINE}")
endif()

# Every source is UTF-8. Without this MSVC reads files with the system code page, and on a Japanese or
# other non-English Windows (code page 932, ...) UTF-8 text in a string breaks the build (libusb's strerror.c).
# The translated game (guest, guest_playback) is plain ASCII and is left out, so turning this on does not
# recompile it.
add_compile_options("$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<NOT:$<IN_LIST:$<TARGET_PROPERTY:NAME>,guest;guest_playback>>>:/utf-8>")

add_subdirectory(port)
