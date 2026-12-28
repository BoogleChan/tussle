# slippi-crt-recomp: the CRT display module, built and tested on its own.
# The game itself (the melee-unlocked fork in game/) has its own build; see docs/PLAN.md.
# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.15)
project(SlippiCrtRecomp LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static C++ runtime: crt_probe.exe and crt_tests.exe run on another PC without the VC++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_subdirectory(src/crt)

option(CRT_BUILD_TESTS "Build the CRT module tests (simulated beam; any platform)" ON)
if(CRT_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
