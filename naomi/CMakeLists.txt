# SPDX-License-Identifier: GPL-3.0-only
cmake_minimum_required(VERSION 3.20)
# (macOS: programs for macOS 13 and later, as MARE's app says, unless told otherwise; not for the building Mac's own alone)
if(NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET OR CMAKE_OSX_DEPLOYMENT_TARGET STREQUAL "")
  set(CMAKE_OSX_DEPLOYMENT_TARGET 13.0 CACHE STRING "the oldest macOS the programs run on")
endif()
project(naomicomp CXX)
# The icon in a Windows program (MARE's, ../assets/icon/icon.ico), Explorer's and the task bar's
if(WIN32)
  enable_language(RC)
endif()
function(recomp_icon target)
  if(WIN32)
    set(rc "${CMAKE_BINARY_DIR}/icon.rc")
    file(CONFIGURE OUTPUT "${rc}" CONTENT "1 ICON \"${CMAKE_SOURCE_DIR}/../assets/icon/icon.ico\"\n1 24 \"${CMAKE_SOURCE_DIR}/../tools/release/windows.manifest\"\n" @ONLY)
    target_sources(${target} PRIVATE "${rc}")
    set_property(SOURCE "${rc}" APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/../assets/icon/icon.ico" "${CMAKE_SOURCE_DIR}/../tools/release/windows.manifest")
  endif()
endfunction()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

# The same floating point results on every compiler and machine: no fused multiply-add the game's code did not do
add_compile_options(-ffp-contract=off -Wall -Wextra -Wno-unused-parameter)

# (the board's picture, worked out on the CPU)
set_source_files_properties(video/board_raster.cpp PROPERTIES COMPILE_OPTIONS -O3)
# (the Elan's lighting: loops over many vertices, made SIMD; nothing reads errno or the floating-point flags)
set_source_files_properties(machine/elan.cpp PROPERTIES COMPILE_OPTIONS "-O3;-fno-math-errno;-fno-trapping-math")

find_package(ZLIB REQUIRED)

# The player's ROM sets, .zip or .7z (recomp-common/archive.h; its LZMA SDK uses its own names, Lzma*, beside liblzma's lzma_*)
include(recomp-common/archive.cmake)

# liblzma (the player's GD-ROM images, CHD, are LZMA-compressed): the system's (macOS: Homebrew's xz)
find_path(LZMA_INCLUDE lzma.h HINTS /opt/homebrew/include /usr/local/include)
if(APPLE) # (compiled in: Homebrew's .dylib is for the building Mac's macOS alone)
  find_library(LZMA_LIBRARY NAMES liblzma.a lzma HINTS /opt/homebrew/lib /usr/local/lib)
else()
  find_library(LZMA_LIBRARY lzma HINTS /opt/homebrew/lib /usr/local/lib)
endif()

# zstd's decoder (newer CHD images, a GD-ROM's or a Dreamcast disc's, are Zstandard-compressed: "cdzs"): zstd 1.5.7,
# BSD, downloaded (its release's archive, checked against its SHA-256) and its decompressor compiled as it is, the C
# one only (no assembly), so that it is the same everywhere
include(FetchContent)
FetchContent_Declare(zstd
    URL https://github.com/facebook/zstd/releases/download/v1.5.7/zstd-1.5.7.tar.gz
    URL_HASH SHA256=eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR no-cmake) # (its sources only: its own build, build/cmake, is not used)
FetchContent_MakeAvailable(zstd)
file(GLOB ZSTD_SOURCES "${zstd_SOURCE_DIR}/lib/common/*.c" "${zstd_SOURCE_DIR}/lib/decompress/*.c")
add_library(zstd_decoder STATIC ${ZSTD_SOURCES})
target_include_directories(zstd_decoder PUBLIC "${zstd_SOURCE_DIR}/lib")
target_compile_definitions(zstd_decoder PRIVATE ZSTD_DISABLE_ASM=1 ZSTD_MULTITHREAD=0 XXH_NAMESPACE=ZSTD_)
target_compile_options(zstd_decoder PRIVATE -w)

add_library(naomi_machine_objects OBJECT
  machine/sh4.cpp
  machine/sh4_memory.cpp
  machine/sh4_timing.cpp
  machine/z80.cpp
  machine/mie.cpp
  machine/mie_native.cpp
  machine/boot.cpp
  machine/dimm.cpp
  machine/arm7.cpp
  machine/aica.cpp
  machine/aica_driver.cpp
  machine/aica_driver_notes.cpp
  machine/aica_driver_tracks.cpp
  machine/aica_driver_check.cpp
  third_party/caique_aica_model.cpp
  machine/pvr.cpp
  machine/render_time.cpp
  machine/render_time_scene.cpp
  machine/naomi.cpp
  machine/elan.cpp
  machine/card_reader.cpp
  machine/files.cpp
  machine/m1.cpp
  machine/gdrom.cpp
  machine/chd.cpp
  video/board_raster.cpp
  video/soft_render.cpp
  video/model_view.cpp
  video/native_video.cpp
  video/library_calls.cpp
  video/wide.cpp
  video/native_board.cpp
  runtime/romset.cpp
  runtime/hle_bios.cpp
  runtime/dispatch.cpp
  runtime/rewrite.cpp
)
target_include_directories(naomi_machine_objects PUBLIC machine)
find_package(Threads REQUIRED) # (machine/beside.h)
target_link_libraries(naomi_machine_objects PUBLIC ZLIB::ZLIB Threads::Threads recomp_archive ${LZMA_LIBRARY} PRIVATE zstd_decoder)
target_include_directories(naomi_machine_objects PRIVATE ${LZMA_INCLUDE})

# The game (GAME), or several games built in this one folder (GAMES, a list: make games, tools/collection.sh), the
# shared code compiled once for all of them. With GAMES, GAME is still the one the headless runner, the self-tests and
# the launcher are built for (its libraries are made too when it is not one of them), and each game's program is made as
# <id>, in GAMES_OUT/<id>/ when that is given (make games: build/<id>/<id>, where the checks look).
set(GAME mvsc2 CACHE STRING "the game whose translations are linked in")
set(GAMES "" CACHE STRING "several game ids (spaces or semicolons between them), built together in this folder (in place of GAME)")
string(REPLACE " " ";" GAMES "${GAMES}")
list(REMOVE_ITEM GAMES "")
set(GAMES_OUT "" CACHE PATH "with GAMES: each game's program put in GAMES_OUT/<id>/ (empty: this folder)")
# The games' translations (WORK_DIR/<game>/gen, made by tools/translate.sh from the player's files; never committed)
set(WORK_DIR ${CMAKE_SOURCE_DIR}/work CACHE PATH "the folder of each game's translations (<game>/gen)")

option(REQUIRE_NATIVE "stop when a game's program or its sound driver has no translation" OFF)

# The features every game has (the game's own sources come with them, below)
add_library(naomi_common_objects OBJECT runtime/hud.cpp runtime/features.cpp runtime/session.cpp runtime/model.cpp runtime/soundtrack.cpp
            recomp-common/settings.cpp recomp-common/menu.cpp)
target_link_libraries(naomi_common_objects PRIVATE naomi_machine_objects)

# Online play (port/netplay.h): rollback, the match over UDP, the introduction service (with recomp-common's list of
# this machine's addresses and its way of running curl)
file(STRINGS ${CMAKE_SOURCE_DIR}/VERSION NAOMICOMP_VERSION LIMIT_COUNT 1)
add_library(naomi_net_objects OBJECT port/netplay.cpp port/again.cpp port/rollback.cpp port/match_replay.cpp ../frontend/replay_viewer.cpp ../frontend/overlay_font.cpp recomp-common/launcher/src/online.cpp recomp-common/launcher/src/run_program.cpp)
# (not compiled in: read from version.txt beside the program, port/app_version.h)
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/version.txt CONTENT "${NAOMICOMP_VERSION}\n" @ONLY)
target_link_libraries(naomi_net_objects PRIVATE naomi_machine_objects ZLIB::ZLIB)

# Every game's game.cfg (the collection's launcher)
file(GLOB ALL_GAME_CFGS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/games/*/game.cfg)
set(ALL_GAMES_INC "")
set(ALL_GAME_IDS "")
foreach(cfg ${ALL_GAME_CFGS})
  get_filename_component(dir ${cfg} DIRECTORY)
  get_filename_component(id ${dir} NAME)
  file(READ ${cfg} text)
  string(APPEND ALL_GAMES_INC "{\"${id}\", R\"cfg(${text})cfg\"},\n")
  list(APPEND ALL_GAME_IDS ${id})
endforeach()
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/generated/all_games.inc CONTENT "${ALL_GAMES_INC}" @ONLY)

# The game program and the launcher need SDL3; without it (CI on Linux) only the board, the headless runner and the
# tests are built
find_package(SDL3 CONFIG)
if(SDL3_FOUND)
# (recomp-common/arcade_screen.cpp: the Arcade monitor page; on Windows with Switchres, downloaded at build time)
include(recomp-common/switchres.cmake)
# The video recording's encoders (port/video_record.h), other projects' code compiled as it is: minih264 (H.264) and
# minimp4 (the MP4 file), CC0, in third_party/ and compiled by port/encoders*.c; and FAAC 2.2 (AAC), LGPL-2.1,
# downloaded (its release's archive, checked against its SHA-256) and compiled with port/faac_config.h: its plain C
# quantizer only, the SSE2 one left out, so that it is the same everywhere (cps2recomp's and sf3comp's, the same)
include(FetchContent)
FetchContent_Declare(faac
    URL https://github.com/knik0/faac/archive/refs/tags/faac-2.2.tar.gz
    URL_HASH SHA256=a93963573907c83e26e8cfabbf80d3a9c360f06ea4ecf1ea6cb74a202494d8d9
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(faac) # (its sources only: it has no CMakeLists.txt, and its own build, meson's, is not used)
file(GLOB FAAC_SOURCES "${faac_SOURCE_DIR}/libfaac/*.c")
list(REMOVE_ITEM FAAC_SOURCES "${faac_SOURCE_DIR}/libfaac/quantize_sse.c")
add_library(video_encoders STATIC port/encoders.c port/encoders_mp4.c ${FAAC_SOURCES})
target_include_directories(video_encoders PUBLIC third_party "${faac_SOURCE_DIR}/include" PRIVATE "${faac_SOURCE_DIR}/libfaac")
# (minih264's colour description on, and its scalable video off: minih264e.h)
target_compile_definitions(video_encoders PRIVATE H264E_VUI_BT709=1 H264E_SVC_API=0 NDEBUG)
target_compile_options(video_encoders PRIVATE -w -include "${CMAKE_CURRENT_SOURCE_DIR}/port/faac_config.h")
if(UNIX AND NOT APPLE)
  target_link_libraries(video_encoders PRIVATE m)
endif()
# The program's own code, the same for every game
add_library(naomi_port_objects OBJECT port/main.cpp port/shading.cpp port/gpu_render.cpp port/hud.cpp port/soundtrack.cpp port/decoders.cpp recomp-common/arcade_screen.cpp
            port/capture.cpp port/scene.cpp port/scene_take.cpp port/video_record.cpp)
target_link_libraries(naomi_port_objects PRIVATE naomi_machine_objects ZLIB::ZLIB SDL3::SDL3 video_encoders)
# (the gamepad's button for the in-game menu, a program started without the launcher: Guide alone, as MARE's ZN programs have it
# (LAUNCHER_MENU_BUTTON), so the left stick's click stays a button the game's actions can have)
target_compile_definitions(naomi_port_objects PRIVATE RECOMP_MENU_BUTTON_DEFAULT="guide")
recomp_switchres(naomi_port_objects)
# (a crash's last lines into the log, and on Windows its calls, as the other games have it)
target_sources(naomi_port_objects PRIVATE ${CMAKE_SOURCE_DIR}/../frontend/crash_log.cpp)
endif()

find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
# What a game's program is made of, as a number, for online play (tools/online_build.py): looked at again in every build, and written only when it is another
function(mare_online_build target id)
  add_custom_target(${target}-online-build COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/../tools/online_build.py ${id} --work ${WORK_DIR} --out ${CMAKE_BINARY_DIR}/generated/${id}/online_build.inc
    BYPRODUCTS ${CMAKE_BINARY_DIR}/generated/${id}/online_build.inc VERBATIM COMMENT "")
  add_dependencies(${target} ${target}-online-build)
endfunction()

# A game's libraries and program: <prefix>machine, <prefix>gen, <prefix>game_config, <prefix>game, <prefix>net
# (static libraries; all but the translations and the game's own made of the shared objects) and the program, the
# target <program> (named <id>). The programs are linked from the same objects in the same order as when each game
# was built in a folder of its own.
function(naomi_game id prefix program)
  file(READ ${CMAKE_SOURCE_DIR}/games/${id}/game.cfg cfg_text)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/games/${id}/game.cfg)

  add_library(${prefix}machine STATIC $<TARGET_OBJECTS:naomi_machine_objects>)
  target_include_directories(${prefix}machine PUBLIC machine)
  target_link_libraries(${prefix}machine PUBLIC ZLIB::ZLIB Threads::Threads recomp_archive ${LZMA_LIBRARY} PRIVATE zstd_decoder)

  file(GLOB gen_sources CONFIGURE_DEPENDS ${WORK_DIR}/${id}/gen/*.cpp)
  if(NOT gen_sources AND REQUIRE_NATIVE)
    message(FATAL_ERROR "${id}: its program is not translated (tools/translate.sh): the interpreter would run it")
  endif()
  if(gen_sources)
    add_library(${prefix}gen STATIC ${gen_sources})
    target_include_directories(${prefix}gen PRIVATE machine runtime)
    target_compile_options(${prefix}gen PRIVATE -O2 -Wno-unused-variable -Wno-unused-label)
  else()
    add_library(${prefix}gen STATIC runtime/no_blocks.cpp)
  endif()

  # The game's sound driver, translated (tools/translate_arm.py)
  file(GLOB sound_sources CONFIGURE_DEPENDS ${WORK_DIR}/${id}/sound/*.cpp)
  if(sound_sources)
    target_sources(${prefix}gen PRIVATE ${sound_sources})
    target_include_directories(${prefix}gen PRIVATE machine runtime)
    set_source_files_properties(${sound_sources} PROPERTIES COMPILE_OPTIONS "-O2;-Wno-unused-label")
  else()
    # (the C++ driver's games too: the rare work it hands back to the ARM)
    if(REQUIRE_NATIVE)
      message(FATAL_ERROR "${id}: its sound driver is not translated (tools/translate_sound.sh): the ARM's interpreter would run it")
    endif()
    target_sources(${prefix}gen PRIVATE runtime/no_arm.cpp)
    target_include_directories(${prefix}gen PRIVATE machine runtime)
  endif()

  # The game's own sources (its features and what they do; the headless runner drives training sessions with them)
  file(GLOB game_sources CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/games/${id}/src/*.cpp)
  # (an object library of its own too, so that its objects come first in the library, as they did: CMake puts a
  # target's own sources after the objects it is given; the order decides the program's layout)
  add_library(${prefix}game_own OBJECT ${game_sources})
  target_link_libraries(${prefix}game_own PRIVATE ${prefix}machine ${prefix}game_config)
  add_library(${prefix}game STATIC $<TARGET_OBJECTS:${prefix}game_own> $<TARGET_OBJECTS:naomi_common_objects>)
  set_target_properties(${prefix}game PROPERTIES LINKER_LANGUAGE CXX)
  target_link_libraries(${prefix}game PUBLIC ${prefix}machine)

  add_library(${prefix}net STATIC $<TARGET_OBJECTS:naomi_net_objects>)
  target_link_libraries(${prefix}net PUBLIC ${prefix}game ${prefix}machine ZLIB::ZLIB)
  if(WIN32)
    target_link_libraries(${prefix}net PUBLIC iphlpapi ws2_32)
  endif()

  # The game's game.cfg, built into the programs (the game and its launcher read it from there)
  file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/generated/${id}/game_cfg.inc CONTENT "R\"cfg(${cfg_text})cfg\"\n" @ONLY)
  add_library(${prefix}game_config STATIC runtime/game_config.cpp ${CMAKE_SOURCE_DIR}/../runtime/online_build.cpp)
  mare_online_build(${prefix}game_config ${id})
  target_include_directories(${prefix}game_config PRIVATE ${CMAKE_BINARY_DIR}/generated/${id} ${CMAKE_BINARY_DIR}/generated)
  # (the shared features read the game's own game.cfg, runtime/features.cpp; the set check in it needs the board)
  target_link_libraries(${prefix}game_config PUBLIC ${prefix}machine)
  target_link_libraries(${prefix}game PUBLIC ${prefix}game_config)

  if(NOT SDL3_FOUND)
    return()
  endif()
  add_executable(${program} $<TARGET_OBJECTS:naomi_port_objects>)
  set_target_properties(${program} PROPERTIES OUTPUT_NAME ${id})
  if(GAMES AND GAMES_OUT)
    set_target_properties(${program} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${GAMES_OUT}/${id})
  endif()
  target_link_libraries(${program} PRIVATE ${prefix}net ${prefix}game ${prefix}machine ${prefix}gen ${prefix}game_config SDL3::SDL3 video_encoders)
  recomp_switchres(${program})
  recomp_icon(${program})
endfunction()

# The games: GAME's libraries keep their names (naomi_machine, naomi_gen and the rest) and its program is the target
# `game`; with GAMES, every game's are naomi_<id>_machine and the rest, and its program the target <id>
if(GAMES)
  set(_ids ${GAMES})
  if(NOT GAME IN_LIST _ids)
    list(APPEND _ids ${GAME})
  endif()
  foreach(id ${_ids})
    naomi_game(${id} naomi_${id}_ ${id})
  endforeach()
  set(P naomi_${GAME}_)
else()
  naomi_game(${GAME} naomi_ game)
  set(P naomi_)
endif()
file(READ ${CMAKE_SOURCE_DIR}/games/${GAME}/game.cfg GAME_CFG_TEXT)

add_executable(naomi-headless port/headless.cpp)
target_link_libraries(naomi-headless ${P}net ${P}game ${P}machine ${P}gen ${P}game_config)
# (with GAMES, each game's too, made only when asked for: ninja <id>-headless, in GAMES_OUT/<id>/naomi-headless, where
# the checks look: HEADLESS, B)
if(GAMES AND GAMES_OUT)
  add_library(naomi_headless_objects OBJECT EXCLUDE_FROM_ALL port/headless.cpp)
  target_link_libraries(naomi_headless_objects PRIVATE ${P}game_config ${P}machine)
  foreach(id ${_ids})
    add_executable(${id}-headless EXCLUDE_FROM_ALL $<TARGET_OBJECTS:naomi_headless_objects>)
    set_target_properties(${id}-headless PROPERTIES OUTPUT_NAME naomi-headless RUNTIME_OUTPUT_DIRECTORY ${GAMES_OUT}/${id})
    target_link_libraries(${id}-headless PRIVATE naomi_${id}_net naomi_${id}_game naomi_${id}_machine naomi_${id}_gen naomi_${id}_game_config)
  endforeach()
endif()

if(SDL3_FOUND)

# The launcher the recomp ports share (recomp-common/launcher), described by launcher/src/description.cpp
function(game_cfg_value key out)
  string(REGEX MATCH "\n${key} = ([^\n]*)" _ "\n${GAME_CFG_TEXT}")
  set(${out} "${CMAKE_MATCH_1}" PARENT_SCOPE)
endfunction()
option(COLLECTION "the launcher is the collection's (every game in games/, each program beside it)" OFF)
if(COLLECTION)
  set(LAUNCHER_COLLECTION ON)
  set(LAUNCHER_CATALOG ${CMAKE_SOURCE_DIR}/games) # (who made each game: the Library's Developer filter)
  set(LAUNCHER_GAME_NAME "Naomicomp")
  set(LAUNCHER_APP_ID io.github.tmcleroy.naomicomp)
  set(LAUNCHER_DISCLAIMER "Not affiliated with Sega, Sammy, Capcom, SNK or Arc System Works.")
  set(LAUNCHER_GAME_EXE naomicomp)
  set(LAUNCHER_HOME_ENV NAOMICOMP_HOME)
else()
  game_cfg_value(name LAUNCHER_GAME_NAME)
  game_cfg_value(app_id LAUNCHER_APP_ID)
  game_cfg_value(disclaimer LAUNCHER_DISCLAIMER)
  set(LAUNCHER_GAME_EXE ${GAME})
  string(TOUPPER "${GAME}_HOME" LAUNCHER_HOME_ENV)
endif()
# (the version VERSION says. This launcher doesn't look for new versions: MARE's does)
file(STRINGS ${CMAKE_SOURCE_DIR}/VERSION LAUNCHER_VERSION LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/VERSION)
set(LAUNCHER_PORT_SOURCES ${CMAKE_SOURCE_DIR}/launcher/src/description.cpp)
include(recomp-common/launcher/launcher.cmake)
target_link_libraries(launcher PRIVATE ${P}game_config ${P}machine ${P}gen)
recomp_icon(launcher)
set_target_properties(launcher PROPERTIES CXX_STANDARD 17)
endif()

# (the render time against scenes a console was timed over; the scenes are not in this repository)
add_executable(render_time_scenes tests/render_time_scenes.cpp)
target_link_libraries(render_time_scenes ${P}machine ${P}gen)

add_executable(board_pixels tests/board_pixels.cpp)
target_link_libraries(board_pixels ${P}machine ${P}gen)

add_executable(cone_light_test tests/cone_light_test.cpp)
target_link_libraries(cone_light_test ${P}machine ${P}gen)
# (a picture for a texture, only what is kept of it drawn: the same as in the whole one)
add_executable(ta_passes_test tests/ta_passes_test.cpp)
target_link_libraries(ta_passes_test ${P}machine ${P}gen)
# (a scene's strips handed on as they are read: the triangles its lists would have held)
add_executable(ta_strips_test tests/ta_strips_test.cpp)
target_link_libraries(ta_strips_test ${P}machine ${P}gen)
add_executable(kept_tiles_test tests/kept_tiles_test.cpp)
target_link_libraries(kept_tiles_test ${P}machine ${P}gen)
add_executable(see_through_order_test tests/see_through_order_test.cpp)
target_link_libraries(see_through_order_test ${P}machine ${P}gen)
add_executable(cpu_time tests/cpu_time.cpp)
target_link_libraries(cpu_time ${P}machine ${P}gen)

add_executable(gdrom_probe tests/gdrom_probe.cpp)
target_link_libraries(gdrom_probe ${P}machine ${P}gen)

add_executable(sh4_test tests/sh4_test.cpp)
target_link_libraries(sh4_test ${P}machine ${P}gen)
add_executable(replay_head_test tests/replay_head_test.cpp)
# (a save state's file: its header, and damaged ones refused; runtime/state.h, ../runtime/state.h, port/state_file.h)
add_executable(state_file_test tests/state_file_test.cpp)
target_link_libraries(state_file_test ZLIB::ZLIB)
add_executable(mie_reply_test tests/mie_reply_test.cpp)
target_link_libraries(mie_reply_test ${P}machine ${P}gen)

# (online play's connecting: the router's forward, the relay's TURN client, a strict network: port/netplay.h)
add_executable(netplay_test tests/netplay_test.cpp)
target_link_libraries(netplay_test ${P}net ${P}game ${P}machine ${P}gen ${P}game_config)

# (online sets: the score of a first to 3, 5 or 10, port/first_to.h)
add_executable(first_to_test tests/first_to_test.cpp)

# (a light-gun game's crosshairs: when each is on show, runtime/gun_sight.h)
add_executable(gun_sight_test tests/gun_sight_test.cpp)
# (... and how fast each is moved: Aim sensitivity, port/light_gun.h)
add_executable(light_gun_test tests/light_gun_test.cpp)
if(SDL3_FOUND)
  target_link_libraries(light_gun_test SDL3::SDL3)
endif()

# (the SOCD cleaner, port/socd.h)
add_executable(socd_test tests/socd_test.cpp)

# (The Typing of the Dead's word lists, games/totd/src/words.h)
add_executable(totd_words_test tests/totd_words_test.cpp games/totd/src/words.cpp)
target_link_libraries(totd_words_test ${P}machine ${P}gen)
# (event-driven Maple keyboard state, port/maple_keys.h)
add_executable(maple_keys_test tests/maple_keys_test.cpp)
if(SDL3_FOUND)
  target_link_libraries(maple_keys_test SDL3::SDL3)
endif()

# (a button down since before the game started, ../frontend/held_at_start.h)
add_executable(held_at_start_test tests/held_at_start_test.cpp)

# (a game's first picture, port/first_picture.h)
add_executable(first_picture_test tests/first_picture_test.cpp)

# (The words clear of the replay viewer's bar: port/hud_cover.h)
add_executable(hud_cover_test tests/hud_cover_test.cpp)
# (Accuracy at 1x, Automatic: port/auto_picture.h)
add_executable(auto_picture_test tests/auto_picture_test.cpp)
# (the sound chip's thread and a board put back: machine/sound_beside.h)
add_executable(sound_beside_test tests/sound_beside_test.cpp)
target_link_libraries(sound_beside_test Threads::Threads)

# (the dummy's Coin keys and the in-game menu, runtime/dummy.h; in a game with the dummy's rows)
add_executable(dummy_menu_test tests/dummy_menu_test.cpp)
target_link_libraries(dummy_menu_test ${P}game ${P}machine ${P}gen ${P}game_config)

# (a move's frames counted by the fight's steps, runtime/training.h)
add_executable(frame_data_lines_test tests/frame_data_lines_test.cpp port/hud.cpp runtime/hud.cpp ../frontend/overlay_font.cpp)
target_link_libraries(frame_data_lines_test ZLIB::ZLIB)
add_executable(frame_data_test tests/frame_data_test.cpp)
target_link_libraries(frame_data_test ${P}game ${P}machine ${P}gen ${P}game_config)

# (short taps kept while an online match waits, port/online_taps.h)
add_executable(online_taps_test tests/online_taps_test.cpp)

# (the game's speed, stills and slowdowns: port/game_speed.h)
add_executable(game_speed_test tests/game_speed_test.cpp)

# (the coin and the menu's chord, port/chord_coin.h)
add_executable(chord_coin_test tests/chord_coin_test.cpp)

# (the Steering row's wheel, runtime/steering.h)
add_executable(steering_test tests/steering_test.cpp)
