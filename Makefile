# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE. The everyday commands (docs/BUILDING.md)
#
#   make [GAME=<id>]   one game's program (build/<id>)
#   make explore [GAME=<id>]   finds that game's code and translates it to C++ (work/<id>; needs its ROM set): once, before `make`
#   make games         every game's
#   make launcher      the launcher too (build/mare-launcher)
#   make app           the Mac app for this Mac (tools/make_app.sh)
#   make check-game GAME=<id>   that game's checks (they need its ROM set, in ROMS)
#   make check-dummy [GAME=<id>]   the training dummy records and replays: one fighting game, or every one
#   make check-rail    the launcher's left menu and collections with a gamepad (builds only the launcher, JOBS= at once; opens two hidden windows at a time)
#   make check         what needs no game: audit, check-common, check-catalog, check-covers
GAME ?= sncwgltd
BUILD ?= build
ROMS ?= ../zn-roms
STV_ROMS ?= ../stv-roms
MODEL2_ROMS ?= ../model2-roms
KANEKO_ROMS ?= ../kaneko-roms
CMAKE_FLAGS ?=
JOBS ?=
# (Model 2's and Kaneko's have an explorer and a native check of their own: docs/MODEL2.md, docs/KANEKO.md)
MODEL2 := $(patsubst games/%/game.cfg,%,$(shell grep -l '^board = model2' games/*/game.cfg))
KANEKO := $(patsubst games/%/game.cfg,%,$(shell grep -l '^board = kaneko' games/*/game.cfg))
GAMES := $(notdir $(patsubst %/game.cfg,%,$(wildcard games/*/game.cfg)))
CCACHE := $(if $(NO_CCACHE),,$(if $(shell command -v ccache 2>/dev/null),-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache))
ifneq ($(CCACHE),)
export CCACHE_DIR ?= $(HOME)/.cache/mare/ccache/dev
endif

.PHONY: explore check-native app game games launcher check check-game check-dummy check-dummy-compiles check-rail check-relay check-online-service check-common check-pages check-lists check-captures check-programs check-online-build check-backups check-import check-kept check-moments check-pads check-tools check-tool-flow check-menu-pad check-catalog check-covers check-sharp check-sharp-follow check-perf-log check-accuracy check-sets check-i18n audit clean configure
game: configure
	cmake --build $(BUILD) $(if $(JOBS),-j$(JOBS)) --target $(GAME) mare-zn-headless
games: configure
	cmake --build $(BUILD) $(if $(JOBS),-j$(JOBS)) --target $(GAMES) mare-zn-headless
launcher: configure
	cmake -S . -B $(BUILD) -DLAUNCHER=ON > /dev/null
	cmake --build $(BUILD) $(if $(JOBS),-j$(JOBS))
configure:
	@cmake -S . -B $(BUILD) $(if $(shell command -v ninja 2>/dev/null),-G Ninja) $(CCACHE) $(CMAKE_FLAGS) > /dev/null
# (a Model 2 game: its own explorer and check)
ifneq ($(filter $(GAME),$(MODEL2)),)
explore: configure
	cmake --build $(BUILD) $(if $(JOBS),-j$(JOBS)) --target mare-model2-explore
	tools/explore_model2.sh $(BUILD) $(MODEL2_ROMS) $(GAME)
check-native: configure
	cmake --build $(BUILD) $(if $(JOBS),-j$(JOBS)) --target $(GAME)-headless mare-model2-headless
	boards/model2/checks/native.sh $(BUILD) $(GAME) $(MODEL2_ROMS)
else ifneq ($(filter $(GAME),$(KANEKO)),)
explore: configure
	cmake --build $(BUILD) $(if $(JOBS),-j$(JOBS)) --target mare-kaneko-headless
	JOBS=$(or $(JOBS),4) tools/explore_kaneko.sh $(BUILD) $(KANEKO_ROMS) $(GAME)
check-native: configure
	cmake --build $(BUILD) $(if $(JOBS),-j$(JOBS)) --target $(GAME)-headless mare-kaneko-headless
	boards/kaneko/checks/native.sh $(BUILD) $(GAME) $(KANEKO_ROMS)
else
explore: configure
	cmake --build $(BUILD) $(if $(JOBS),-j$(JOBS)) --target mare-zn-explore mare-stv-explore
	STV_ROMS=$(STV_ROMS) JOBS=$(or $(JOBS),4) tools/explore.sh $(BUILD) $(ROMS) $(if $(filter command line,$(origin GAME)),$(GAME),$(filter-out $(MODEL2) $(KANEKO),$(GAMES)))
check-native: configure
	cmake --build $(BUILD) $(if $(JOBS),-j$(JOBS)) --target $(GAME)-headless mare-zn-headless mare-stv-headless
	boards/zn/checks/native.sh $(BUILD) $(GAME) $(GAME_ROMS)
endif
app:
	JOBS=$(JOBS) tools/make_app.sh
check: audit check-common check-dummy-compiles check-pages check-lists check-captures check-programs check-online-build check-backups check-import check-kept check-moments check-pads check-tools check-catalog check-covers check-sharp check-sharp-follow check-perf-log check-accuracy check-sets check-i18n check-online-service
GAME_ROMS = $(if $(filter $(GAME),$(KANEKO)),$(KANEKO_ROMS),$(if $(filter $(GAME),$(MODEL2)),$(MODEL2_ROMS),$(if $(shell grep '^board = stv' games/$(GAME)/game.cfg),$(STV_ROMS),$(ROMS))))
check-game: check-native
	boards/zn/checks/state.sh $(BUILD) $(GAME) $(GAME_ROMS)
	boards/zn/checks/rollback.sh $(BUILD) $(GAME) $(GAME_ROMS)
	boards/zn/checks/title.sh $(BUILD) $(GAME) $(GAME_ROMS)
	@# (a play kept, then watched: the game's own program, so not with a board's that isn't the ZN's)
	@if ! grep -qE '^board = (stv|model2)' games/$(GAME)/game.cfg; then cmake --build $(BUILD) $(if $(JOBS),-j$(JOBS)) --target $(GAME) > /dev/null && python3 boards/zn/checks/replays.py $(BUILD) $(GAME) $(GAME_ROMS) 6000 plain; fi
	$(if $(filter $(GAME),$(MODEL2)),boards/model2/checks/shown.sh $(BUILD) $(GAME) $(GAME_ROMS))
	@grep -q '^players = 1$$' games/$(GAME)/game.cfg || boards/zn/checks/online.sh $(BUILD) $(GAME) $(GAME_ROMS)
	@if grep -q fight:: games/$(GAME)/src/features.cpp; then $(MAKE) check-dummy GAME=$(GAME); fi
# the training dummy's Record and Replay (boards/zn/checks/dummy.cpp): the game named with GAME=, or every fighting game, three at a time
# (the board's clock: every run starts at the same second)
FIGHTERS := $(patsubst games/%/src/features.cpp,%,$(shell grep -l fight:: games/*/src/features.cpp))
DUMMIES := $(if $(filter command line,$(origin GAME)),$(GAME),$(FIGHTERS))
check-dummy: configure
	cmake --build $(BUILD) $(if $(JOBS),-j$(JOBS)) --target $(addsuffix -dummy,$(DUMMIES))
	@export MARE_CLOCK=1798000000; printf '%s\n' $(DUMMIES) | xargs -P 3 -I {} sh -c 'id=$$1; roms=$(ROMS); grep -q "^board = stv" games/$$id/game.cfg && roms=$(STV_ROMS); grep -q "^board = model2" games/$$id/game.cfg && roms=$(MODEL2_ROMS); out=$(BUILD)/checks/$$id-dummy; $$out $$roms > $$out.txt 2>&1; code=$$?; cat $$out.txt; exit $$code' sh {}
# (that check still compiles for each board: a game of the ZN, the ST-V and the Model 2; nothing is run)
check-dummy-compiles: configure
	cmake --build $(BUILD) $(if $(JOBS),-j$(JOBS)) --target dummy-compiles-zn dummy-compiles-stv dummy-compiles-model2
# the launcher with a gamepad: its left menu, and collections made, filled and deleted
check-rail: configure
	cmake -S . -B $(BUILD) -DLAUNCHER=ON > /dev/null
	cmake --build $(BUILD) -j$(or $(JOBS),2) --target mare-launcher launcher_rules_test
	$(BUILD)/launcher_rules_test
	python3 tools/check_rail.py $(BUILD)
	python3 tools/check_lists.py $(BUILD)
	python3 tools/check_big_settings.py $(BUILD)
	python3 tools/check_covers_told.py $(BUILD)
check-relay:
	boards/zn/checks/relay.sh $(BUILD) $(GAME) $(ROMS)
check-online-service:
	node --test online/test/*.test.js
# (docs/SETS.md says what the games' settings do)
check-sets:
	python3 tools/set_list.py --check
audit:
	tools/audit.sh
	naomi/tools/audit.sh
check-common: configure
	tools/sync-common.sh --check
	cmake --build $(BUILD) $(if $(JOBS),-j$(JOBS)) --target mare-card-check mare-sound-code-check > /dev/null
	$(BUILD)/mare-card-check
	$(BUILD)/mare-sound-code-check
# (the copies of the player's settings and saves, broken on purpose and put back: frontend/player_backup.h)
check-backups:
	@mkdir -p $(BUILD)
	$(CXX) -std=c++17 -O2 -Wall -Wextra tests/player_backup_test.cpp -o $(BUILD)/player_backup_test -pthread
	$(BUILD)/player_backup_test $(BUILD)/player_backup_work
# (the player's things copied from the apps of before: launcher/src/player_import.h)
check-import:
	@mkdir -p $(BUILD)
	$(CXX) -std=c++17 -O2 -Wall -Wextra tests/player_import_test.cpp recomp-common/settings.cpp -o $(BUILD)/player_import_test -pthread
	$(BUILD)/player_import_test $(BUILD)/player_import_work
# (a list's pages: recomp-common/launcher/src/pages.h)
check-pages:
	@mkdir -p $(BUILD)
	$(CXX) -std=c++20 -O2 -Wall -Wextra tests/pages_test.cpp -o $(BUILD)/pages_test
	$(BUILD)/pages_test
# (the player's collections and saved views as files: launcher/src/kept_lists.h)
check-lists:
	@mkdir -p $(BUILD)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Irecomp-common/launcher/src tests/kept_lists_test.cpp -o $(BUILD)/kept_lists_test
	$(BUILD)/kept_lists_test $(BUILD)/kept_lists_work
# (the videos and pictures the games saved, for the Captures page: launcher/src/captures.h)
check-captures:
	@mkdir -p $(BUILD)
	$(CXX) -std=c++17 -O2 -Wall -Wextra tests/captures_test.cpp -o $(BUILD)/captures_test
	$(BUILD)/captures_test $(BUILD)/captures_work
# (the number two copies of a game must have the same of to play online: tools/online_build.py)
check-online-build:
	tests/online_build_test.py
# (one game's program installed from a release, and updates without the games that aren't here: launcher/src/program_install.h)
check-programs:
	@mkdir -p $(BUILD)
	$(CXX) -std=c++17 -O2 -Wall -Wextra -DLAUNCHER_UPDATE_PARTS=1 -Irecomp-common -Irecomp-common/launcher/src tests/program_install_test.cpp launcher/src/program_install.cpp recomp-common/launcher/src/update.cpp recomp-common/launcher/src/run_program.cpp -lz -pthread -o $(BUILD)/program_install_test
	tests/program_install_test.py $(BUILD)/program_install_test $(BUILD)/program_install_work
# (Save all replays' files: the oldest go, the ones the player keeps don't: frontend/kept_name.h)
check-kept:
	@mkdir -p $(BUILD)
	$(CXX) -std=c++20 -O2 -Wall -Wextra tests/kept_replays_test.cpp -lz -o $(BUILD)/kept_replays_test -pthread
	$(BUILD)/kept_replays_test $(BUILD)/kept_replays_work
# (what the replay viewer goes back to: frontend/viewer_moment.h)
check-moments:
	@mkdir -p $(BUILD)
	$(CXX) -std=c++20 -O2 -Wall -Wextra tests/viewer_moment_test.cpp -o $(BUILD)/viewer_moment_test
	$(BUILD)/viewer_moment_test
	$(CXX) -std=c++20 -O2 -Wall -Wextra -Wno-unused-function tests/viewer_differs_test.cpp frontend/replay_viewer.cpp frontend/overlay_font.cpp -pthread -lz -o $(BUILD)/viewer_differs_test
	$(BUILD)/viewer_differs_test
	$(CXX) -std=c++20 -O2 -Wall -Wextra tests/packed_state_test.cpp -o $(BUILD)/packed_state_test
	$(BUILD)/packed_state_test
	$(CXX) -std=c++20 -O2 -Wall -Wextra tests/replay_seek_test.cpp frontend/replay_viewer.cpp frontend/overlay_font.cpp -pthread -lz -o $(BUILD)/replay_seek_test
	$(BUILD)/replay_seek_test
# (the names of a gamepad's buttons, of each kind: frontend/pad_in_use.h)
check-pads: configure
	cmake --build $(BUILD) $(if $(JOBS),-j$(JOBS)) --target pad_in_use_test replay_controls_test > /dev/null
	$(BUILD)/pad_in_use_test
	$(BUILD)/replay_controls_test
# (a game button given a tool's input in one game leaves the tool it in the others: tests/tool_buttons_test.cpp)
check-tools: configure
	cmake --build $(BUILD) $(if $(JOBS),-j$(JOBS)) --target tool_buttons_test naomi_rewind_test layer_parts_test side_covers_test > /dev/null
	$(BUILD)/tool_buttons_test
	$(BUILD)/naomi_rewind_test
	$(BUILD)/layer_parts_test
	$(BUILD)/side_covers_test
# (the same through the launcher: SF EX Plus's Set up buttons, then Rival Schools' and Marvel vs. Capcom 2's settings.ini;
# needs the launcher and sfexp, rvschool built, and the sets)
check-tool-flow: configure
	cmake --build $(BUILD) $(if $(JOBS),-j$(JOBS)) --target mare-launcher sfexp rvschool > /dev/null
	tools/check_tool_buttons.sh $(BUILD) $(ROMS) ../naomi-roms
# (the in-game menu by gamepad, a virtual one: the tabs, Controls, Rewind and its notice, Gadgets, in a ZN, an ST-V and a
# Model 2 game; a hidden window each, one at a time, so not in check. GAMES_PAD: others. NAOMI_PAD=<id>: a NAOMI game too,
# its program built first by naomi's make GAME=<id>)
GAMES_PAD ?= sfexp groovef vf2
NAOMI_PAD ?=
check-menu-pad: configure
	cmake --build $(BUILD) $(if $(JOBS),-j$(JOBS)) --target $(GAMES_PAD) > /dev/null
	$(if $(NAOMI_PAD),$(MAKE) -C naomi game GAME=$(NAOMI_PAD) > /dev/null)
	python3 tools/check_menu_pad.py $(BUILD) $(ROMS) $(STV_ROMS) $(MODEL2_ROMS) ../naomi-roms $(filter-out $(NAOMI_PAD),$(GAMES_PAD)) $(NAOMI_PAD)
check-sharp:
	@mkdir -p $(BUILD)
	$(CXX) -std=c++20 -O2 -Wall -Wextra tests/old_choices_test.cpp recomp-common/settings.cpp -o $(BUILD)/old_choices_test
	$(BUILD)/old_choices_test
	$(CXX) -std=c++20 -O2 -Wall -Wextra tests/auto_early_test.cpp -o $(BUILD)/auto_early_test
	$(BUILD)/auto_early_test
# (the larger picture's list, followed on a thread of its own: the same as drawn at once, and no two threads at the same memory)
check-sharp-follow:
	@mkdir -p $(BUILD)
	$(CXX) -std=c++20 -O2 -Wall -Wextra tests/sharp_follow_test.cpp boards/zn/sharp.cpp boards/zn/gpu.cpp -pthread -o $(BUILD)/sharp_follow_test
	$(BUILD)/sharp_follow_test
	@# (a compiler older than its macOS makes programs whose thread sanitizer crashes before main: an empty one is tried first)
	@echo 'int main() {}' | $(CXX) -x c++ -fsanitize=thread - -o $(BUILD)/sanitizer_starts
	@if $(BUILD)/sanitizer_starts > /dev/null 2>&1; then set -ex; \
		$(CXX) -std=c++20 -O1 -g -fsanitize=thread tests/sharp_follow_test.cpp boards/zn/sharp.cpp boards/zn/gpu.cpp -pthread -o $(BUILD)/sharp_follow_test_threads; \
		$(BUILD)/sharp_follow_test_threads; \
	else echo "sharp-follow: SKIPPED under the thread sanitizer, which can't start any program on this computer"; fi
# (game.log's times with the options in use, and the table made of them: frontend/perf_log.h)
check-perf-log:
	@mkdir -p $(BUILD)
	$(CXX) -std=c++20 -O2 -Wall -Wextra tests/perf_log_test.cpp -o $(BUILD)/perf_log_test
	$(BUILD)/perf_log_test
	$(CXX) -std=c++20 -O2 -Wall -Wextra tests/look_time_test.cpp -o $(BUILD)/look_time_test
	$(BUILD)/look_time_test
	$(CXX) -std=c++20 -O2 -Wall -Wextra -pthread tests/save_writer_test.cpp -o $(BUILD)/save_writer_test
	$(BUILD)/save_writer_test
	$(BUILD)/perf_log_test log | python3 tools/perf_table.py - | grep -q '^| Run-ahead=1 frame; Rewind=On (short) | 1 | 9.0 | 9.0 | 9.0 | 0 |'
check-catalog:
	python3 recomp-common/launcher/catalog/check_manifest.py --require .
	python3 tools/check_online_games.py
	python3 tools/check_added.py
# every game has a cover, and the launcher's choice of covers knows it
check-covers:
	python3 tools/check_covers.py
# every menu row has a translation in Spanish, Korean and Brazilian Portuguese
check-i18n:
	python3 tools/check_i18n.py
# every game says what it was compared with, and what is not known (docs/ACCURACY.md)
check-accuracy:
	python3 tools/accuracy.py --check
clean:
	rm -rf $(BUILD)
