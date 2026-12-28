# Melee NTSC 1.02, statically recompiled: the translated game (guest), the host runtime, and the
# executables that run it (melee_port, and melee_port_playback for replays). Windows x64, MSVC.
cmake_minimum_required(VERSION 3.15)
enable_language(C)
find_package(Python3 COMPONENTS Interpreter REQUIRED)

message(STATUS "melee: CPU baseline ${MELEE_CPU_BASELINE}")

# ---- version ----
file(STRINGS "${PROJECT_SOURCE_DIR}/VERSION" MELEE_PORT_VERSION LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/VERSION")
# VERSIONINFO wants four comma separated numbers.
string(REPLACE "." ";" MELEE_VERSION_PARTS "${MELEE_PORT_VERSION}")
list(LENGTH MELEE_VERSION_PARTS MELEE_VERSION_PART_COUNT)
while(MELEE_VERSION_PART_COUNT LESS 4)
  list(APPEND MELEE_VERSION_PARTS "0")
  list(LENGTH MELEE_VERSION_PARTS MELEE_VERSION_PART_COUNT)
endwhile()
list(SUBLIST MELEE_VERSION_PARTS 0 3 MELEE_VERSION_PARTS)
# The build number (build.bat counts successful builds in build_number.txt and passes it): shown as
# "0.9.201 (build 37)", and the fourth number of the file version. 0: a build that didn't count, the version alone.
set(MELEE_BUILD_NUMBER "0" CACHE STRING "Build number shown after the version (build.bat counts it)")
list(APPEND MELEE_VERSION_PARTS "${MELEE_BUILD_NUMBER}")
list(JOIN MELEE_VERSION_PARTS "," MELEE_VERSION_COMMAS)
if(MELEE_BUILD_NUMBER GREATER 0)
  set(MELEE_PORT_VERSION_SHOWN "${MELEE_PORT_VERSION} (build ${MELEE_BUILD_NUMBER})")
else()
  set(MELEE_PORT_VERSION_SHOWN "${MELEE_PORT_VERSION}")
endif()
# One small header holds it, included only by main.cpp, host.cpp and melee.rc: a new build number recompiles
# those, not the whole runtime (configure_file leaves the header alone when nothing in it changed).
set(MELEE_VERSION_DIR "${CMAKE_CURRENT_BINARY_DIR}/version")
file(WRITE "${MELEE_VERSION_DIR}/melee_version.h.new"
  "// Made by CMake from src/VERSION and the build number. Don't edit.\n#pragma once\n"
  "#define MELEE_PORT_VERSION \"${MELEE_PORT_VERSION_SHOWN}\"\n"
  "#define MELEE_VERSION_COMMAS ${MELEE_VERSION_COMMAS}\n"
  "#define MELEE_BUILD ${MELEE_BUILD_NUMBER}\n")
configure_file("${MELEE_VERSION_DIR}/melee_version.h.new" "${MELEE_VERSION_DIR}/melee_version.h" COPYONLY)
message(STATUS "melee: version ${MELEE_PORT_VERSION_SHOWN}")

# ---- the translated game ----
set(PORT_GEN "${CMAKE_CURRENT_SOURCE_DIR}/generated" CACHE PATH "Guest translation source directory")
if(NOT EXISTS "${PORT_GEN}/guest_sources.cmake")
  message(FATAL_ERROR "port: generated code missing; run python tools/recomp/recomp.py (recompile.bat)")
endif()
include("${PORT_GEN}/guest_sources.cmake")
# A second checkout of the same generated code can link an existing guest.lib instead of compiling
# it again (several GB of objects).
set(MELEE_PREBUILT_GUEST "" CACHE FILEPATH "Link this guest.lib (built from identical port/generated) instead of compiling it")
if(MELEE_PREBUILT_GUEST)
  add_library(guest STATIC IMPORTED GLOBAL)
  set_target_properties(guest PROPERTIES IMPORTED_LOCATION "${MELEE_PREBUILT_GUEST}")
  target_include_directories(guest INTERFACE "${PORT_GEN}" "${CMAKE_CURRENT_SOURCE_DIR}/runtime/ppc")
  target_compile_features(guest INTERFACE cxx_std_17)
else()
  add_library(guest STATIC ${GUEST_SOURCES} "${PORT_GEN}/function_names.cpp" "${PORT_GEN}/gecko_data.cpp")
  target_include_directories(guest PUBLIC "${PORT_GEN}" runtime/ppc)
  target_include_directories(guest PRIVATE runtime/hle)   # gecko_data.h: run-time optional code flags
  target_compile_features(guest PUBLIC cxx_std_17)
  target_compile_options(guest PRIVATE /bigobj /EHsc ${MELEE_ARCH_FLAG} /fp:precise /wd4102 /wd4101 /wd4189 /W1)
  target_compile_definitions(guest PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
endif()

# ---- third-party libraries ----
file(GLOB ENET_SOURCES third_party/enet/*.c)
add_library(port_enet STATIC ${ENET_SOURCES})
target_include_directories(port_enet PUBLIC third_party/enet/include)
target_compile_definitions(port_enet PRIVATE _CRT_SECURE_NO_WARNINGS _WINSOCK_DEPRECATED_NO_WARNINGS)
target_link_libraries(port_enet PUBLIC ws2_32 winmm)
# libopus 1.5.2 (BSD, third_party/opus/LICENSE), as Melee Unlocked builds it: the decoder for the Switch's Opus songs
# (runtime/cosmetics_audio/opus_file.cpp: Smash Ultimate's .nus3audio and .lopus). Float build, plain C.
file(GLOB OPUS_SOURCES third_party/opus/celt/*.c third_party/opus/silk/*.c third_party/opus/silk/float/*.c third_party/opus/src/*.c)
add_library(port_opus STATIC ${OPUS_SOURCES})
target_include_directories(port_opus PUBLIC third_party/opus/include
  PRIVATE third_party/opus third_party/opus/celt third_party/opus/silk third_party/opus/silk/float third_party/opus/src)
target_compile_definitions(port_opus PRIVATE OPUS_BUILD USE_ALLOCA PACKAGE_VERSION="1.5.2" _CRT_SECURE_NO_WARNINGS)
if(MSVC)
  target_compile_options(port_opus PRIVATE /W0)
else()
  target_compile_options(port_opus PRIVATE -w)
  target_compile_definitions(port_opus PRIVATE HAVE_LRINTF HAVE_LRINT)
endif()
# libwebp 1.5.0's decoder (BSD, third_party/libwebp/COPYING): the WebP thumbnails SSBM Nucleus shows for its stage
# skins and effects (runtime/cosmetics/webp_file.cpp). Plain C; its own files choose SSE2 where the compiler has it.
file(GLOB WEBP_SOURCES third_party/libwebp/src/dec/*.c third_party/libwebp/src/dsp/*.c third_party/libwebp/src/utils/*.c)
add_library(port_webp STATIC ${WEBP_SOURCES})
target_include_directories(port_webp PUBLIC third_party/libwebp)
target_compile_definitions(port_webp PRIVATE _CRT_SECURE_NO_WARNINGS)
if(MSVC)
  target_compile_options(port_webp PRIVATE /W0)
else()
  target_compile_options(port_webp PRIVATE -w)
endif()
# libusb, as Dolphin uses for the GameCube adapter (WinUSB, libusbK and libusb-win32 drivers alike).
add_library(port_libusb STATIC
  third_party/libusb/libusb/core.c
  third_party/libusb/libusb/descriptor.c
  third_party/libusb/libusb/hotplug.c
  third_party/libusb/libusb/io.c
  third_party/libusb/libusb/strerror.c
  third_party/libusb/libusb/sync.c
  third_party/libusb/libusb/os/events_windows.c
  third_party/libusb/libusb/os/threads_windows.c
  third_party/libusb/libusb/os/windows_common.c
  third_party/libusb/libusb/os/windows_usbdk.c
  third_party/libusb/libusb/os/windows_winusb.c)
target_include_directories(port_libusb PUBLIC third_party/libusb/libusb PRIVATE third_party/libusb/msvc)
target_compile_definitions(port_libusb PRIVATE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(port_libusb PUBLIC advapi32 ole32 setupapi)

# ---- host runtime: CPU helpers, memory, HLE, host services, renderers ----
file(GLOB RUNTIME_SOURCES CONFIGURE_DEPENDS runtime/ppc/*.cpp runtime/hle/*.cpp runtime/host/*.cpp runtime/gx/*.cpp
  runtime/online/*.cpp runtime/cosmetics/*.cpp runtime/cosmetics_audio/*.cpp)
list(REMOVE_ITEM RUNTIME_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/runtime/ppc/leaf_stencils.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/runtime/ppc/leaf_translator.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/runtime/ppc/ram_translator.cpp")
add_library(runtime STATIC ${RUNTIME_SOURCES} third_party/slippilib/SlippiGame.cpp)
# ASIO output: the Steinberg ASIO SDK host files only, under the SDK's GPL Version 3 option (see
# third_party/asio/README.txt). The SDK's registry helpers use the ANSI API.
set(MELEE_ASIO_SOURCES third_party/asio/asio.cpp third_party/asio/asiodrivers.cpp third_party/asio/asiolist.cpp)
target_sources(runtime PRIVATE ${MELEE_ASIO_SOURCES})
set_source_files_properties(${MELEE_ASIO_SOURCES} PROPERTIES COMPILE_OPTIONS "/UUNICODE;/U_UNICODE;/W0")
# The replay code list a playback build was translated against (--extra-gct-base and its size), so it
# can tell a player when a replay comes from a different Slippi version.
set(MELEE_PLAYBACK_GCT_BASE "0" CACHE STRING "Guest address of the replay code list this playback build was translated for")
set(MELEE_PLAYBACK_GCT_SIZE "0" CACHE STRING "Size in bytes of that replay code list")
target_compile_definitions(runtime PRIVATE
  MELEE_PLAYBACK_GCT_BASE=${MELEE_PLAYBACK_GCT_BASE}u MELEE_PLAYBACK_GCT_SIZE=${MELEE_PLAYBACK_GCT_SIZE}u
  NOMINMAX _CRT_SECURE_NO_WARNINGS _SILENCE_CXX17_CODECVT_HEADER_DEPRECATION_WARNING)
target_include_directories(runtime PUBLIC "${MELEE_VERSION_DIR}" runtime/ppc runtime/host runtime/hle runtime/gx runtime/online runtime/cosmetics "${PORT_GEN}" third_party
  third_party/vulkan-headers/include third_party/dxc/include)
# Phillip's AI (runtime/hle/phillip_ai.cpp) runs its policies with onnxruntime, loaded at run time from
# beside the game: only the headers are needed to build.
target_include_directories(runtime PRIVATE third_party/onnxruntime/include)
target_include_directories(runtime PRIVATE runtime/abi)   # mu_host.h, for runtime/hle/phillip_menu.cpp
target_link_libraries(runtime PUBLIC port_opus port_webp)
target_compile_features(runtime PUBLIC cxx_std_17)
# The compiled-shader cache folder is named after the shader generator, so a build whose shaders
# changed never loads another build's cache.
file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/runtime/gx/gx_shader.cpp" GX_SHADER_HASH)
file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/runtime/gx/gx_shader.h" GX_LAYOUT_HASH)
file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/runtime/gx/gx_d3d11.cpp" GX_PIPELINE_HASH)
string(SHA256 GX_CACHE_HASH "${GX_SHADER_HASH}${GX_LAYOUT_HASH}${GX_PIPELINE_HASH}")
target_compile_definitions(runtime PRIVATE GX_SHADER_CACHE_VERSION="${GX_CACHE_HASH}")
# Vulkan's recipes (vk_recipes.bin) name SPIR-V files and pack the pipeline state as gx_vulkan.cpp does:
# they are used only by a build with the same generator and the same gx_vulkan.cpp (its cache folder
# keeps the SPIR-V and the driver's cache across updates; the recipes are rebuilt from GX state).
file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/runtime/gx/gx_vulkan.cpp" GX_VULKAN_HASH)
file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/runtime/gx/gx_ubershader.cpp" GX_UBER_HASH)
string(SHA256 GX_VULKAN_CACHE_HASH "${GX_CACHE_HASH}${GX_VULKAN_HASH}${GX_UBER_HASH}")
target_compile_definitions(runtime PRIVATE GX_VULKAN_CACHE_VERSION="${GX_VULKAN_CACHE_HASH}")
target_compile_options(runtime PRIVATE /EHsc ${MELEE_ARCH_FLAG} /fp:precise /W3)
include(runtime/ppc/ram_translator.cmake)
target_link_libraries(runtime PUBLIC port_enet port_libusb advapi32 bcrypt d3d11 d3d12 dxgi d3dcompiler xinput9_1_0 winmm
  user32 gdi32 setupapi winusb hid ole32 shell32 winhttp crypt32)

# ---- the game ----
# ---- CRT mode: the project's CRT display module (its crt folder, beside this checkout) and Switchres,
# which setup.bat fetches next to it. Without them the game builds without CRT mode.
set(MELEE_CRT_DIR "${CMAKE_SOURCE_DIR}/crt" CACHE PATH "slippi-crt-recomp's crt folder (the CRT display module)")
set(SWITCHRES_DIR "${CMAKE_SOURCE_DIR}/../third_party/switchres" CACHE PATH "Switchres source (setup.bat fetches it)")
set(MELEE_HAS_CRT OFF)
if(WIN32 AND EXISTS "${MELEE_CRT_DIR}/CMakeLists.txt" AND EXISTS "${SWITCHRES_DIR}/switchres_wrapper.h")
  set(CRT_BUILD_PROBE OFF CACHE BOOL "" FORCE)
  add_subdirectory("${MELEE_CRT_DIR}" crt)
  set(MELEE_HAS_CRT ON)
  message(STATUS "CRT mode: ${MELEE_CRT_DIR}, Switchres at ${SWITCHRES_DIR}")
else()
  message(STATUS "CRT mode: not built (${MELEE_CRT_DIR} or Switchres at ${SWITCHRES_DIR} missing)")
endif()

# The code list a Native match's replay declares (Slippi's General Codes and Lagless FoD offline, the
# online table online), made from the code sets at build time: replay metadata, never run.
set(MELEE_NATIVE_GEN "${CMAKE_CURRENT_BINARY_DIR}/generated_native")
get_filename_component(MELEE_REPO_TOOLS "${CMAKE_CURRENT_SOURCE_DIR}/../../tools" ABSOLUTE)
add_custom_command(OUTPUT "${MELEE_NATIVE_GEN}/native_recording_codes.h"
  COMMAND Python3::Interpreter "${MELEE_REPO_TOOLS}/native_recording_codes.py" "${MELEE_NATIVE_GEN}/native_recording_codes.h"
  DEPENDS "${MELEE_REPO_TOOLS}/native_recording_codes.py" "${MELEE_REPO_TOOLS}/recomp/gecko.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/slippi_sys/GameSettings/GALE01r2.ini"
    "${CMAKE_CURRENT_SOURCE_DIR}/slippi_sys_general/GameSettings/GALE01r2.ini"
  COMMENT "Native replays: the recorded code lists"
  VERBATIM)
# Training CE's art (TM-CE's own bytes, and where the pieces it copied from Melee are on the disc), for
# the builder that makes its files from the player's disc once, beside the extracted files
# (runtime/host/training_ce_files.cpp, in the runtime library).
set(TRAINING_CE_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/../sourceport/game/training_ce/assets")
# Volleyball Mode's court and sounds (Akaneia's) are built and served with them.
set(AKANEIA_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/../sourceport/game/akaneia/assets")
# So are Smashketball's and Soccer's (tools/court_builder makes them).
set(REMIX_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/../sourceport/game/remix/assets")
file(GLOB TRAINING_CE_ASSET_FILES CONFIGURE_DEPENDS "${TRAINING_CE_ASSETS}/*/manifest.json" "${TRAINING_CE_ASSETS}/*/own.bin"
  "${AKANEIA_ASSETS}/GrMVb/*" "${AKANEIA_ASSETS}/volley.ssm" "${REMIX_ASSETS}/*.dat" "${REMIX_ASSETS}/*.ssm")
add_custom_command(OUTPUT "${MELEE_NATIVE_GEN}/training_ce_assets.h"
  COMMAND Python3::Interpreter "${MELEE_REPO_TOOLS}/training_ce/embed_assets.py" "${TRAINING_CE_ASSETS}" "${AKANEIA_ASSETS}" "${REMIX_ASSETS}" "${MELEE_NATIVE_GEN}/training_ce_assets.h"
  DEPENDS "${MELEE_REPO_TOOLS}/training_ce/embed_assets.py" ${TRAINING_CE_ASSET_FILES}
  COMMENT "Training CE: its art's source"
  VERBATIM)
target_sources(runtime PRIVATE "${MELEE_NATIVE_GEN}/training_ce_assets.h")
# The recorded examples on its event menu's television (app/source/event_clip_files.cpp).
set(EVENT_CLIPS "${CMAKE_CURRENT_SOURCE_DIR}/app/source/event_clips")
file(GLOB EVENT_CLIP_FILES CONFIGURE_DEPENDS "${EVENT_CLIPS}/*.clip")
add_custom_command(OUTPUT "${MELEE_NATIVE_GEN}/event_clip_data.h"
  COMMAND Python3::Interpreter "${MELEE_REPO_TOOLS}/event_clips/embed_clips.py" "${EVENT_CLIPS}" "${MELEE_NATIVE_GEN}/event_clip_data.h"
  DEPENDS "${MELEE_REPO_TOOLS}/event_clips/embed_clips.py" ${EVENT_CLIP_FILES}
  COMMENT "Training CE: its event menu's recordings"
  VERBATIM)
target_include_directories(runtime PRIVATE "${MELEE_NATIVE_GEN}")

function(melee_executable name guest_target description)
  # WIN32: no console window on a double-click; main() reattaches to a parent console when there is one.
  # The launcher (app/launcher): Melee-styled menus drawn with the game's renderer before boot.
  add_executable(${name} WIN32 app/main.cpp app/settings.cpp app/controls.cpp app/controllers_menu.cpp app/online_menu.cpp app/crt_mode.cpp app/vsync_pacer.cpp app/screenshot.cpp app/melee.rc app/utf8.manifest
    app/launcher/canvas.cpp app/launcher/hsd_model.cpp app/launcher/hsd_anim.cpp app/launcher/fighter_model.cpp app/launcher/stage_model.cpp app/launcher/match_camera.cpp app/launcher/menu_art.cpp app/launcher/menu_sounds.cpp app/launcher/launcher.cpp
    app/launcher/launcher_host.cpp app/launcher/particles.cpp app/launcher/effects.cpp app/launcher/effects_fighters.cpp app/launcher/effects_sounds.cpp app/launcher/replay_audio.cpp
    app/launcher/fighter_dynamics.cpp app/launcher/stadium_screen.cpp app/launcher/hit_detect.cpp app/launcher/match_hud.cpp app/launcher/col_anim.cpp app/launcher/effects_colanim.cpp app/launcher/effects_articles.cpp
    app/launcher/lobby_screen.cpp app/launcher/lobby_practice.cpp app/launcher/lobby_spectate.cpp app/launcher/lobby_presets.cpp app/launcher/label_text.cpp app/launcher/tour_kit.cpp app/launcher/highlights.cpp app/launcher/event_clip.cpp app/launcher/cosmetics_ui.cpp app/launcher/select_preview.cpp app/launcher/portrait_studio.cpp app/launcher/soft_gx.cpp
    app/launcher/update_popup.cpp)
  # Both engines in one program (Settings > Game > Engine): the translated game (guest_target) and the
  # Source Port's host (app/source), which loads melee_game.dll when Native is chosen.
  target_sources(${name} PRIVATE app/source/source_host.cpp "${MELEE_NATIVE_GEN}/native_recording_codes.h"
    app/source/event_clip_files.cpp "${MELEE_NATIVE_GEN}/event_clip_data.h")
  target_include_directories(${name} PRIVATE app app/launcher runtime/abi "${MELEE_NATIVE_GEN}")
  # dbghelp: crash minidump. comdlg32: the disc image dialog. shell32: the command line on a restart.
  target_link_libraries(${name} PRIVATE runtime ${guest_target} dbghelp comdlg32 shell32)
  if(MELEE_HAS_CRT)
    target_link_libraries(${name} PRIVATE crt_win32)
    target_compile_definitions(${name} PRIVATE MELEE_HAS_CRT)
  endif()
  target_compile_options(${name} PRIVATE /EHsc)
  target_compile_definitions(${name} PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS
    MELEE_RC_DESCRIPTION="${description}" MELEE_RC_INTERNAL_NAME="${name}" MELEE_RC_ORIGINAL_FILENAME="${name}.exe")
  if(MELEE_CPU_BASELINE STREQUAL "AVX2")
    target_compile_definitions(${name} PRIVATE MELEE_NEEDS_AVX2)
  endif()
  # The Vulkan renderer compiles its shaders with DXC (loaded at run time from beside the game).
  foreach(dxc_dll dxcompiler.dll dxil.dll)
    add_custom_command(TARGET ${name} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${CMAKE_CURRENT_SOURCE_DIR}/third_party/dxc/bin/${dxc_dll}" "$<TARGET_FILE_DIR:${name}>/${dxc_dll}")
  endforeach()
  # GameSetup_gui.dat and slpCSS.dat are Nintendo-derived whole files: they are never committed or
  # shipped. The program rebuilds them from the player's own disc at start (runtime/host/sysgen.cpp)
  # with the patches in sys_deltas/, copied beside it as deltas/.
  add_custom_command(TARGET ${name} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${name}>/deltas"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/sys_deltas/manifest.json"
      "${CMAKE_CURRENT_SOURCE_DIR}/sys_deltas/GameSetup_gui.dat.vcdiff" "${CMAKE_CURRENT_SOURCE_DIR}/sys_deltas/slpCSS.dat.vcdiff"
      "$<TARGET_FILE_DIR:${name}>/deltas")
  # onnxruntime for Phillip's AI, when tools/fetch_onnxruntime.py has fetched it (the game runs
  # without it; only the AI needs it).
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/onnxruntime/bin/onnxruntime.dll")
    add_custom_command(TARGET ${name} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${CMAKE_CURRENT_SOURCE_DIR}/third_party/onnxruntime/bin/onnxruntime.dll" "$<TARGET_FILE_DIR:${name}>/onnxruntime.dll")
  endif()
endfunction()

melee_executable(melee_port guest "Melee NTSC 1.02 (Recomp and Native)")
add_custom_command(TARGET melee_port POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/slippi_sys" "$<TARGET_FILE_DIR:melee_port>/Sys"
  # Native replay playback reads which of a replay's codes affect gameplay from Slippi's injection lists
  # (source_host.cpp replay_codes); the playback Sys has them, the normal one did not.
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/slippi_sys_playback/Slippi/InjectionLists"
    "$<TARGET_FILE_DIR:melee_port>/Sys/Slippi/InjectionLists"
  COMMAND ${CMAKE_COMMAND} -E rm -f "$<TARGET_FILE_DIR:melee_port>/Sys/GameFiles/GALE01/GameSetup_gui.dat"
    "$<TARGET_FILE_DIR:melee_port>/Sys/GameFiles/GALE01/slpCSS.dat")
# Mang0's AI for any opponent, when tools/fetch_pro_ai.py has fetched it: the only one that comes with the game (it can't
# be downloaded by itself; the presets fetch the others).
set(PRO_AI "${CMAKE_CURRENT_SOURCE_DIR}/third_party/pro_ai/bin/falco_d18_mang0_v1.onnx")
if(EXISTS "${PRO_AI}")
  add_custom_command(TARGET melee_port POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:melee_port>/Phillip"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PRO_AI}" "$<TARGET_FILE_DIR:melee_port>/Phillip/falco_d18_mang0_v1.onnx")
endif()

# The Source Port (app/source, docs/source-port-plan-2026-12-18.md) is the Native engine of melee_port
# itself (melee_executable above): the same program and runtime, with the game from melee_game.dll
# (src/sourceport, built with MinGW GCC by build.bat), which goes beside the program.

# Replay playback build: the same runtime with the game translated against the Slippi Playback code
# set (python port/recomp/recomp.py --sys-dir port/slippi_sys_playback --out port/generated_playback).
if(NOT PORT_GEN_PLAYBACK)
  set(PORT_GEN_PLAYBACK "${CMAKE_CURRENT_SOURCE_DIR}/generated_playback")
endif()
if(EXISTS "${PORT_GEN_PLAYBACK}/guest_sources.cmake")
  include("${PORT_GEN_PLAYBACK}/guest_sources.cmake")
  add_library(guest_playback STATIC ${GUEST_SOURCES} "${PORT_GEN_PLAYBACK}/function_names.cpp" "${PORT_GEN_PLAYBACK}/gecko_data.cpp")
  target_include_directories(guest_playback BEFORE PUBLIC "${PORT_GEN_PLAYBACK}")
  target_include_directories(guest_playback PUBLIC runtime/ppc)
  target_include_directories(guest_playback PRIVATE runtime/hle)
  target_compile_features(guest_playback PUBLIC cxx_std_17)
  target_compile_options(guest_playback PRIVATE /bigobj /EHsc ${MELEE_ARCH_FLAG} /fp:precise /wd4102 /wd4101 /wd4189 /W1)
  target_compile_definitions(guest_playback PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
  melee_executable(melee_port_playback guest_playback "Melee NTSC 1.02 replay playback")
  add_custom_command(TARGET melee_port_playback POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/slippi_sys_playback" "$<TARGET_FILE_DIR:melee_port_playback>/SysPlayback"
    COMMAND ${CMAKE_COMMAND} -E rm -f "$<TARGET_FILE_DIR:melee_port_playback>/SysPlayback/GameFiles/GALE01/GameSetup_gui.dat"
      "$<TARGET_FILE_DIR:melee_port_playback>/SysPlayback/GameFiles/GALE01/slpCSS.dat")
endif()

# ---- unit tests (no disc needed) ----
function(melee_unit_test name source)
  add_executable(port_${name}_test ${source} ${ARGN})
  target_include_directories(port_${name}_test PRIVATE runtime runtime/ppc runtime/host runtime/hle runtime/gx "${PORT_GEN}" third_party)
  target_compile_features(port_${name}_test PRIVATE cxx_std_17)
  target_compile_options(port_${name}_test PRIVATE /EHsc)
  target_compile_definitions(port_${name}_test PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
  add_test(NAME port_${name} COMMAND port_${name}_test)
endfunction()
melee_unit_test(ax_ucode tests/ax_ucode_test.cpp runtime/hle/ax_ucode.cpp)
melee_unit_test(vcdiff tests/vcdiff_test.cpp runtime/host/vcdiff.cpp)
melee_unit_test(hps_bound tests/hps_bound_test.cpp)   # includes jukebox.cpp with its own host stand-ins
melee_unit_test(hps_file tests/hps_file_test.cpp)   # Cosmetics > Audio's song format (runtime/cosmetics_audio/); includes its sources and jukebox.cpp
target_link_libraries(port_hps_file_test PRIVATE ole32 shell32 port_opus)
melee_unit_test(opus_file tests/opus_file_test.cpp)           # Cosmetics > Audio: the Switch's Opus songs into sound (runtime/cosmetics_audio/opus_file.h)
target_link_libraries(port_opus_file_test PRIVATE port_opus)
target_include_directories(port_opus_file_test PRIVATE third_party/opus/include)
melee_unit_test(select_files tests/select_files_test.cpp runtime/cosmetics/skin.cpp runtime/cosmetics/places.cpp)   # the select's fighters in memory (runtime/hle/select_files.h); the disc image when given one
melee_unit_test(sfx tests/sfx_test.cpp)                       # Cosmetics > Audio > Sound effects (runtime/cosmetics_audio/sfx.h); the disc's banks when given a folder
melee_unit_test(brstm_file tests/brstm_file_test.cpp)         # Cosmetics > Audio: a BRSTM file into sound (runtime/cosmetics_audio/brstm_file.h)
melee_unit_test(audio_lists tests/audio_lists_test.cpp)       # Cosmetics > Audio's song lists and the pick (runtime/cosmetics_audio/lists.h)
melee_unit_test(stage_music tests/stage_music_test.cpp)       # the stage's song from the player's list (runtime/hle/stage_music.h), stand-ins for the host
melee_unit_test(jukebox_after tests/jukebox_after_test.cpp)   # a song that starts when another ends (jukebox.h after(): the Results list)
melee_unit_test(audio_library tests/audio_library_test.cpp)   # Cosmetics > Audio's song library (runtime/cosmetics_audio/library.h); includes its sources
target_link_libraries(port_hps_bound_test PRIVATE ole32 shell32)
target_link_libraries(port_jukebox_after_test PRIVATE ole32 shell32)
target_link_libraries(port_brstm_file_test PRIVATE port_opus)
target_link_libraries(port_audio_library_test PRIVATE port_opus)
melee_unit_test(box_melee tests/box_melee_test.cpp)
melee_unit_test(recentre_hold tests/recentre_hold_test.cpp)   # header-only (runtime/host/recentre_hold.h)
melee_unit_test(port_seats tests/port_seats_test.cpp)   # header-only (runtime/host/port_seats.h)
melee_unit_test(typing_keys tests/typing_keys_test.cpp)   # header-only (runtime/host/typing_keys.h)
melee_unit_test(pad_shape tests/pad_shape_test.cpp)   # header-only (runtime/host/pad_shape.h)
melee_unit_test(controls tests/controls_test.cpp app/controls.cpp)
melee_unit_test(memory_range tests/memory_range_test.cpp)
melee_unit_test(ram_watch tests/ram_watch_test.cpp)
melee_unit_test(draw_batch tests/draw_batch_test.cpp)
melee_unit_test(texture_snapshot tests/texture_snapshot_test.cpp runtime/gx/gx_texture.cpp)
melee_unit_test(vulkan_recipes tests/vulkan_recipes_test.cpp)
melee_unit_test(backend_dispatch tests/backend_dispatch_test.cpp runtime/gx/gx_backend_dispatch.cpp)
melee_unit_test(slippilib_bounds tests/slippilib_bounds_test.cpp third_party/slippilib/SlippiGame.cpp)
melee_unit_test(native_replay_stream tests/native_replay_stream_test.cpp runtime/hle/native_replay_stream.cpp)
melee_unit_test(native_savestate tests/native_savestate_test.cpp runtime/hle/native_savestate.cpp)
melee_unit_test(early_trust tests/early_trust_test.cpp)   # header-only (src/sourceport/game/shim/mu_early_trust.h)
melee_unit_test(input_timing tests/input_timing_test.cpp)   # header-only (runtime/host/input_timing.h)
melee_unit_test(early_input tests/early_input_test.cpp)   # header-only rules (runtime/host/early_input_rules.h)
melee_unit_test(fullscreen_keep tests/fullscreen_keep_test.cpp)   # header-only (runtime/host/fullscreen_keep.h)
target_compile_definitions(port_slippilib_bounds_test PRIVATE _SILENCE_CXX17_CODECVT_HEADER_DEPRECATION_WARNING)
melee_unit_test(unlock_code_policy tests/unlock_code_policy_test.cpp)
melee_unit_test(hle_card tests/hle_card_lifecycle_test.cpp runtime/hle/hle_card.cpp)
melee_unit_test(pad_report tests/pad_report_test.cpp runtime/host/playstation_pad.cpp runtime/host/hid_pad.cpp)
target_link_libraries(port_pad_report_test PRIVATE hid user32)
# These link the whole runtime (and so the translated game). port_ram_translator is defined in
# runtime/ppc/ram_translator.cmake.
foreach(t slippi_netplay_rematch slippi_lobby_round slippi_lobby_guests slippi_spectate)
  melee_unit_test(${t} tests/${t}_test.cpp)
  target_link_libraries(port_${t}_test PRIVATE runtime guest)
endforeach()
set_tests_properties(port_slippi_netplay_rematch PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE)
set_tests_properties(port_slippi_lobby_round PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
set_tests_properties(port_slippi_lobby_guests PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)
target_link_libraries(port_slippi_lobby_round_test PRIVATE ws2_32)
