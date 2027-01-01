# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# What the launcher needs of the NAOMI and Atomiswave games (naomi/): their descriptions and the check of their sets, which
# reads a set as the board does. Its `port` namespace and its describe functions have the names this repository's own have:
# compiled under others here. A library, launcher_naomi; the games' programs are built by naomi/CMakeLists.txt.
include(FetchContent)
set(N ${CMAKE_SOURCE_DIR}/naomi)
find_path(LZMA_INCLUDE lzma.h HINTS /opt/homebrew/include /usr/local/include)
# (the static one where there is one: the program then needs nothing installed)
find_library(LZMA_LIBRARY NAMES liblzma.a lzma HINTS /opt/homebrew/lib /usr/local/lib)
FetchContent_Declare(zstd
    URL https://github.com/facebook/zstd/releases/download/v1.5.7/zstd-1.5.7.tar.gz
    URL_HASH SHA256=eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR no-cmake)
FetchContent_MakeAvailable(zstd)
file(GLOB ZSTD_SOURCES "${zstd_SOURCE_DIR}/lib/common/*.c" "${zstd_SOURCE_DIR}/lib/decompress/*.c")
add_library(launcher_zstd STATIC ${ZSTD_SOURCES})
target_include_directories(launcher_zstd PUBLIC "${zstd_SOURCE_DIR}/lib")
target_compile_definitions(launcher_zstd PRIVATE ZSTD_DISABLE_ASM=1 ZSTD_MULTITHREAD=0 XXH_NAMESPACE=ZSTD_)
target_compile_options(launcher_zstd PRIVATE -w)

file(GLOB cfgs CONFIGURE_DEPENDS ${N}/games/*/game.cfg)
set(all "")
foreach(cfg ${cfgs})
  get_filename_component(dir ${cfg} DIRECTORY)
  get_filename_component(id ${dir} NAME)
  file(READ ${cfg} text)
  string(APPEND all "{\"${id}\", R\"cfg(${text})cfg\"},\n")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${cfg})
  set(last "${text}")
endforeach()
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/generated/launcher_naomi/all_games.inc CONTENT "${all}" @ONLY)
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/generated/launcher_naomi/game_cfg.inc CONTENT "R\"cfg(${last})cfg\"\n" @ONLY)

file(GLOB machine ${N}/machine/*.cpp ${N}/video/*.cpp)
add_library(launcher_naomi STATIC ${machine} ${N}/third_party/caique_aica_model.cpp ${N}/runtime/romset.cpp ${N}/runtime/hle_bios.cpp
  ${N}/runtime/dispatch.cpp ${N}/runtime/rewrite.cpp ${N}/runtime/no_blocks.cpp ${N}/runtime/no_arm.cpp ${N}/runtime/game_config.cpp ${N}/games/totd/src/words.cpp ${N}/launcher/src/description.cpp)
target_include_directories(launcher_naomi PRIVATE ${CMAKE_BINARY_DIR}/generated/launcher_naomi ${N}/machine ${LZMA_INCLUDE}
  ${N}/recomp-common ${N}/recomp-common/launcher/src) # (its own copy, the same commit as this one: one kind of header in a file)
foreach(copy recomp-common naomi/recomp-common)
  file(STRINGS ${CMAKE_SOURCE_DIR}/${copy}/COMMIT its_commit REGEX "^commit ")
  list(APPEND common_commits "${its_commit}")
endforeach()
list(REMOVE_DUPLICATES common_commits)
list(LENGTH common_commits common_count)
if(NOT common_count EQUAL 1)
  message(FATAL_ERROR "recomp-common/ and naomi/recomp-common/ are of different commits (${common_commits}): run tools/sync-common.sh and naomi/tools/sync-common.sh")
endif()
target_compile_options(launcher_naomi PRIVATE -ffp-contract=off -w)
# (the version is the app's: its games read it from version.txt, as the others do)
set_source_files_properties(${N}/launcher/src/description.cpp PROPERTIES COMPILE_DEFINITIONS
  "LAUNCHER_COLLECTION=1;LAUNCHER_VERSION=\"${RECOMP_VERSION}\""
  COMPILE_OPTIONS "-include;${CMAKE_SOURCE_DIR}/launcher/src/naomi_names.h")
target_link_libraries(launcher_naomi PUBLIC ZLIB::ZLIB Threads::Threads recomp_archive ${LZMA_LIBRARY} PRIVATE launcher_zstd SDL3::SDL3)
# (dr_flac, which both boards' disc images need, is compiled in each)
set_source_files_properties(${N}/machine/chd.cpp PROPERTIES COMPILE_DEFINITIONS "DRFLAC_API=static;DRFLAC_PRIVATE=static")
