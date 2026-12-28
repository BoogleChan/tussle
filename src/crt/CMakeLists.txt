# CRT display module.
#   crt_core   portable: beam timing, frame-delay budget ("auto-bias"), frame delay, calibration,
#              frame delay on a VRR screen (vrr_pacer.h)
#   crt_win32  Windows: D3DKMT scanline, precise clock, Switchres mode switching, CrtDisplay,
#              Groovy MiSTer output (groovy_mister.h: the picture streamed to a MiSTer over UDP)
#   crt_vulkan Windows: Vulkan presenter for CRT mode (Vulkan 1.0+, Immediate present, exclusive fullscreen)
# SPDX-License-Identifier: GPL-3.0-or-later

add_library(crt_core STATIC
  src/scan_timing.cpp
  src/frame_budget.cpp
  src/frame_delay.cpp
  src/vrr_pacer.cpp
  src/std_clock.cpp)
target_include_directories(crt_core PUBLIC include)
target_compile_features(crt_core PUBLIC cxx_std_17)

if(WIN32)
  set(SWITCHRES_DIR "${CMAKE_CURRENT_LIST_DIR}/../../third_party/switchres" CACHE PATH "Switchres source (setup.bat fetches it)")
  if(NOT EXISTS "${SWITCHRES_DIR}/switchres_wrapper.h")
    message(FATAL_ERROR "Switchres not found at ${SWITCHRES_DIR}. Run setup.bat first.")
  endif()
  file(READ "${SWITCHRES_DIR}/modeline.cpp" _sr_modeline)
  if(MSVC AND NOT _sr_modeline MATCHES "sr_max_")
    message(FATAL_ERROR "Switchres at ${SWITCHRES_DIR} lacks the MSVC fixes. Run setup.bat (it applies patches/switchres-msvc.patch).")
  endif()

  # The Windows source list from Switchres' own makefile, built static (SR_WIN32_STATIC).
  add_library(switchres STATIC
    ${SWITCHRES_DIR}/monitor.cpp
    ${SWITCHRES_DIR}/modeline.cpp
    ${SWITCHRES_DIR}/switchres.cpp
    ${SWITCHRES_DIR}/display.cpp
    ${SWITCHRES_DIR}/custom_video.cpp
    ${SWITCHRES_DIR}/log.cpp
    ${SWITCHRES_DIR}/switchres_wrapper.cpp
    ${SWITCHRES_DIR}/edid.cpp
    ${SWITCHRES_DIR}/display_windows.cpp
    ${SWITCHRES_DIR}/custom_video_ati_family.cpp
    ${SWITCHRES_DIR}/custom_video_ati.cpp
    ${SWITCHRES_DIR}/custom_video_adl.cpp
    ${SWITCHRES_DIR}/custom_video_pstrip.cpp
    ${SWITCHRES_DIR}/resync_windows.cpp)
  target_include_directories(switchres PUBLIC "${SWITCHRES_DIR}")
  target_compile_definitions(switchres PUBLIC SR_WIN32_STATIC PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
  target_compile_features(switchres PUBLIC cxx_std_17)
  if(MSVC)
    target_compile_options(switchres PRIVATE /W0 /utf-8)
  endif()
  target_link_libraries(switchres PUBLIC user32 gdi32 advapi32)

  # LZ4 (BSD 2-clause, third_party/lz4): the Groovy MiSTer output's optional picture compression.
  add_library(crt_lz4 STATIC third_party/lz4/lz4.c)
  target_include_directories(crt_lz4 PUBLIC third_party/lz4)

  add_library(crt_win32 STATIC
    src/win32/win32.cpp
    src/win32/crt_mode_switchres.cpp
    src/win32/crt_display.cpp
    src/groovy_mister.cpp
    src/win32/mister_modeline.cpp)
  target_compile_definitions(crt_win32 PRIVATE _WINSOCK_DEPRECATED_NO_WARNINGS)
  target_link_libraries(crt_win32 PUBLIC crt_core switchres PRIVATE crt_lz4 gdi32 user32 winmm avrt ws2_32 iphlpapi)

  # The game (game/port/CMakeLists.txt) uses crt_win32 only, and turns this off.
  option(CRT_BUILD_PROBE "Build the Vulkan presenter and crt_probe" ON)
  if(NOT CRT_BUILD_PROBE)
    return()
  endif()

  # Vulkan output (the game's target backend). Headers only: vulkan-1.dll is loaded at run time,
  # so neither the build nor the CRT PC needs the Vulkan SDK.
  set(VULKAN_HEADERS_DIR "${CMAKE_CURRENT_LIST_DIR}/../../third_party/Vulkan-Headers" CACHE PATH "Vulkan-Headers (setup.bat fetches it)")
  if(NOT EXISTS "${VULKAN_HEADERS_DIR}/include/vulkan/vulkan.h")
    message(FATAL_ERROR "Vulkan headers not found at ${VULKAN_HEADERS_DIR}. Run setup.bat first.")
  endif()
  add_library(crt_vulkan STATIC src/win32/vk_presenter.cpp)
  target_include_directories(crt_vulkan PUBLIC "${VULKAN_HEADERS_DIR}/include")
  target_link_libraries(crt_vulkan PUBLIC crt_win32)

  add_executable(crt_probe tools/crt_probe.cpp)
  target_link_libraries(crt_probe PRIVATE crt_vulkan)
  # run_probe.bat next to crt_probe.exe: copy the two to the CRT PC and run it there. The .bat is a local
  # helper (.bat files are not committed), so a fresh clone builds without it.
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/run_probe.bat")
    add_custom_command(TARGET crt_probe POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/tools/run_probe.bat"
              "$<TARGET_FILE_DIR:crt_probe>/run_probe.bat")
  endif()
endif()
