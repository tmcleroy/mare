# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
# The everyday commands, the same in every recomp port (cps2recomp's, spelunkomp's, neogecomp's). A game's program is
# built with its translated code when work/<id>/gen holds it (tools/translate.sh: made from your own ROM set), and
# without it otherwise: then it runs the game in the SH-4 interpreter.
#
#   make [GAME=<id>]          one game's program, build/<id>/<id> (mvsc2 unless named), with its headless runner
#   make games                every game's program, build/<id>/<id>, all built in one folder (build/games: the
#                             shared code compiled once for all of them)
#   make launcher             the collection's launcher, build/collection/build/naomicomp-launcher
#   make collection           every game and the launcher together in build/collection (tools/collection.sh)
#   make app                  the macOS app with every game (tools/make_app.sh --collection)
#   make check GAME=<id>      the translation's gate on the game's set: interpreter and translated code the same at
#                             every frame (tools/check.sh; ROMS=folder of the sets, ../naomi-roms unless named);
#                             without GAME: audit, check-common, check-catalog and tests, the checks that need no game
#   make check-rewrites GAME=<id>   the rewrites' gate (tools/check_rewrites.sh)
#   make check-online GAME=<id>     online play between two copies on this machine (tools/check_online.sh)
#   make check-sound-back GAME=<id> the sound the same with rollback, run-ahead, Draw at once and Rewind (tools/check_sound_put_back.sh)
#   make check-common         the copy of recomp-common is as recomp-common gave it (tools/sync-common.sh --check)
#   make check-catalog        every game's catalog entry (games/<id>/game.toml) as recomp-common's checker wants it
#   make audit                nothing from a game, no keys, no personal paths, the license lines (tools/audit.sh)
#   make tests                the self-tests that need no game (CI's)
# (make check with GAME= given checks that game; without, the checks that need no game)
GAME_GIVEN := $(filter command line environment,$(origin GAME))
GAME ?= mvsc2
BUILD_TYPE ?= Release
CMAKE_FLAGS ?=
ROMS ?= ../naomi-roms
# ccache, where there is one (NO_CCACHE=1: not): one cache for every tree of this repository
# (~/.cache/naomicomp/ccache/dev), so a build after a change compiles only what the change touched. (cps2recomp's layout)
CCACHE_ARGS := $(if $(NO_CCACHE),,$(if $(shell command -v ccache 2>/dev/null),-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache))
ifneq ($(CCACHE_ARGS),)
export CCACHE_DIR ?= $(HOME)/.cache/naomicomp/ccache/dev
export CCACHE_BASEDIR ?= $(CURDIR)
export CCACHE_MAXSIZE ?= 4G
else
CCACHE_ARGS := -UCMAKE_C_COMPILER_LAUNCHER -UCMAKE_CXX_COMPILER_LAUNCHER
endif
export CCACHE_ARGS
GAMES := $(notdir $(patsubst %/game.cfg,%,$(wildcard games/*/game.cfg)))
TESTS := sh4_test replay_head_test state_file_test mie_reply_test socd_test maple_keys_test totd_words_test netplay_test first_to_test online_taps_test game_speed_test frame_data_test frame_data_lines_test held_at_start_test first_picture_test auto_picture_test sound_beside_test hud_cover_test dummy_menu_test gun_sight_test light_gun_test kept_tiles_test see_through_order_test ta_passes_test ta_strips_test cone_light_test

.PHONY: all game games launcher collection app check check-rewrites check-online check-sound-back check-common check-catalog audit tests

all: game

game:
	cmake -S . -B build/$(GAME) -G Ninja -DGAME=$(GAME) -DCMAKE_BUILD_TYPE=$(BUILD_TYPE) $(CCACHE_ARGS) $(CMAKE_FLAGS)
	ninja -C build/$(GAME) game naomi-headless

games:
	cmake -S . -B build/games -G Ninja -DGAME=$(GAME) -DGAMES="$(GAMES)" -DGAMES_OUT=$(CURDIR)/build -DCMAKE_BUILD_TYPE=$(BUILD_TYPE) $(CCACHE_ARGS) $(CMAKE_FLAGS)
	ninja -C build/games $(GAMES)

launcher:
	cmake -S . -B build/collection/build -G Ninja -DGAME=$(GAME) -DCOLLECTION=ON -DCMAKE_BUILD_TYPE=$(BUILD_TYPE) $(CCACHE_ARGS) $(CMAKE_FLAGS)
	ninja -C build/collection/build naomicomp-launcher

collection:
	tools/collection.sh

app: collection
	tools/make_app.sh --collection

ifneq ($(GAME_GIVEN),)
check: game
	GAME=$(GAME) B=build/$(GAME) tools/check.sh $(ROMS)
else
check: audit check-common check-catalog tests
endif

check-rewrites: game
	GAME=$(GAME) B=build/$(GAME) tools/check_rewrites.sh $(ROMS)

check-online: game
	GAME=$(GAME) ROMS=$(ROMS) tools/check_online.sh

check-sound-back: game
	GAME=$(GAME) tools/check_sound_put_back.sh $(ROMS)

check-common:
	@tools/sync-common.sh --check

check-catalog:
	@python3 recomp-common/launcher/catalog/check_manifest.py --require .

audit:
	@tools/audit.sh

tests:
	cmake -S . -B build/$(GAME) -G Ninja -DGAME=$(GAME) -DCMAKE_BUILD_TYPE=$(BUILD_TYPE) $(CCACHE_ARGS) $(CMAKE_FLAGS)
	ninja -C build/$(GAME) $(TESTS)
	@for t in $(TESTS); do build/$(GAME)/$$t || exit 1; done
	@python3 tools/check_dummy.py --self-test
