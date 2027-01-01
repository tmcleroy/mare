#!/bin/zsh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#
# A picture a game draws for a texture (Virtua Fighter 4's reflecting floors, Virtua Tennis 2) is drawn only where it is kept
# (video/soft_render.cpp). Each one drawn whole as well, and all of the video memory compared: not a byte may differ. The same
# with made-up scenes, in seconds and without a game: kept_tiles_test. Stage 20 of vf4 to frame 9,000 found what that now checks.
#
#   GAME=<id> tools/check_kept_tiles.sh ROMS [FRAMES]   (after `make GAME=<id>`; PRESS="--coin F --press F:N:MASK ..." to get it into
#                                                        play. vf4's floors: STAGES="19 20 21", its stage put in at frame STAGE_AT,
#                                                        between the select and the fight's loading)
GAME=${GAME:?GAME=<id>}
ROMS=${1:?usage: GAME=<id> tools/check_kept_tiles.sh ROMS [FRAMES]}
FRAMES=${2:-9000}
failed=0
for stage in ${=STAGES:--}; do
    POKE=()
    [ $stage = - ] || POKE=(--poke ${STAGE_AT:-3600}:0C2926DC:$(printf %x $stage))
    said=$(NAOMICOMP_TEXTURE_BOTH=1 build/$GAME/naomi-headless --game games/$GAME/game.cfg --roms $ROMS --frames $FRAMES ${=PRESS} $POKE 2>&1 >/dev/null |
        grep -E "^pictures for textures|^OTHER BYTES")
    echo "$GAME${${stage:#-}:+, stage $stage}: ${said:-no picture for a texture was drawn}"
    [[ $said == *", 0 with other bytes"* ]] || failed=1
done
exit $failed
