#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Grows the translation's coverage (cps2recomp's `make explore`, for the SH-4): runs the game many ways with the
# translated build, records the blocks the interpreter still has to run, and merges them into
# work/<game>/blocks-explore.txt for tools/translate.sh. Then retranslate (tools/translate.sh ROMS 0: it adds them to
# the committed block list, games/<game>/block_list/, by address, length and hash), rebuild, and tools/check.sh.
#   tools/explore.sh ROMS [SEEDS [FRAMES]]   (GAME=mvsc2, B=build/$GAME, JOBS=4 at once, FIRST=1 the first seed;
#                                             STATIC=N also records blocks found by following the code N steps;
#                                             KINDS="training arcade versus" the kinds of run for each seed)
# For each seed: a training session (random characters, stage and play, both sides, meter full), a game against the
# computer (random play to the continue screen and the game's end), two players against each other (rounds to the
# KO or time over), and for the first seed the attract loop and the operator's test menu. Each run is printed with its
# interpreted share; NAOMICOMP_INTERPRETED=FILE on a run lists what is left.
set -e
cd "$(dirname "$0")/.."
ROMS=${1:?usage: tools/explore.sh ROMS [SEEDS [FRAMES]]}
SEEDS=${2:-4}
FRAMES=${3:-20000}
GAME=${GAME:-mvsc2}
B=${B:-build/$GAME}
JOBS=${JOBS:-4}
FIRST=${FIRST:-1}
KINDS=${KINDS:-training arcade versus}
OUT=work/$GAME/explore
mkdir -p $OUT
[ ! -f $B/build.ninja ] || ninja -C $B naomi-headless >/dev/null # (a program built elsewhere is run as it is)
# Where the game takes its coins and Start (the checks' recipes), and its stages
case $GAME in
mvsc2) CFG=""; COIN=2300; START=2450; COINS="--coin 2300 --coin 2310"; STAGES=0
    RECIPE="--coin 2300 --press 2450:10:8000"; P0=2600; P1=3700; PSTEP=90 ;;
cvs2|cvs2mf) CFG="--game games/$GAME/game.cfg"; COIN=1700; START=1900; COINS="--coin 1700 --coin 1710 --coin 1720 --coin 1730"; STAGES=11
    RECIPE="--coin 1700 --coin 1750 --press 1900:8:8000"; P0=2100; P1=3500; PSTEP=60 ;;
ggxx) CFG="--game games/ggxx/game.cfg"; COIN=900; START=1000; COINS="--coin 900 --coin 910 --coin 920 --coin 930"; STAGES=0
    RECIPE="--coin 900 --coin 950 --press 1000:10:8000"; P0=1300; P1=2300; PSTEP=200
    # (no training session yet: its kinds are the games against the computer and between two players)
    KINDS=$(echo " $KINDS " | sed 's/ training / /') ;;
ggxxac) CFG="--game games/ggxxac/game.cfg"; COIN=1300; START=2100; COINS="--coin 1300 --coin 1310 --coin 1320 --coin 1330 --press 1900:8:8000"; STAGES=0
    # (the first Start, at 1900, goes from the opening to the title; the second starts the game)
    RECIPE="--coin 1300 --coin 1350 --press 1900:10:8000 --press 2100:10:8000"; P0=2400; P1=3400; PSTEP=200
    KINDS=$(echo " $KINDS " | sed 's/ training / /') ;;
fotns) CFG="--game games/fotns/game.cfg"; COIN=1500; START=1700; COINS="--coin 1500 --coin 1510 --coin 1520 --coin 1530"; STAGES=0
    RECIPE="--coin 1500 --coin 1560 --press 1700:10:8000"; P0=1900; P1=3400; PSTEP=90
    KINDS=$(echo " $KINDS " | sed 's/ training / /') ;;
mbaa) CFG="--game games/mbaa/game.cfg ${DRAW:---no-draw}"; COIN=1800; START=2000; COINS="--coin 1800 --coin 1810 --coin 1820 --coin 1830"; STAGES=0
    RECIPE="--coin 1800 --coin 1860 --press 2000:8:8000"; P0=2300; P1=3300; PSTEP=60
    KINDS=$(echo " $KINDS " | sed 's/ training / /') ;;
dolphin) CFG="--game games/dolphin/game.cfg ${DRAW:---no-draw}"; COIN=0; START=1300; STAGES=0
    # (a shooter: free play keeps the credits up, and player 1's lives (0x8C2486C8) are held at 3, so random play goes
    # on through the stages instead of ending at the continue screen in stage 1; "versus" is the two players together.
    # The title from about frame 1200. No picture drawn unless DRAW=" ")
    COINS="--features free_play --poke 1800:0C2486C8:3"
    RECIPE="--features free_play --press 1300:10:8000"; P0=1500; P1=3400; PSTEP=90
    KINDS=$(echo " $KINDS " | sed 's/ training / /') ;;
mslug6) CFG="--game games/mslug6/game.cfg ${DRAW:---no-draw}"; COIN=0; START=2600; STAGES=0
    # (a run-and-gun: free play keeps the credits up and takes the attract show to the title. Start at 2600 leaves it for
    # the mode select, button 1 at 3000 and 3400 takes the mode and the soldier; Mission 1 from about 5000. Player 1's
    # soldiers (0x8C3D3B07) are held at 2, so random play goes on through the missions instead of ending at the
    # continue screen. "versus" is the two players together. No picture drawn unless DRAW=" ")
    COINS="--features free_play --press 3000:8:0200 --press 3400:8:0200 --poke 5000:0C3D3B07:2"
    RECIPE="--features free_play --press 2600:10:8000 --press 3000:10:0200 --press 3400:10:0200"; P0=5200; P1=6400; PSTEP=90
    KINDS=$(echo " $KINDS " | sed 's/ training / /') ;;
ikaruga) CFG="--game games/ikaruga/game.cfg ${DRAW:---no-draw}"; COIN=0; START=1400; STAGES=0
    # (a shooter: free play keeps the credits up. Start at frame 1000 leaves the brightness screen the board shows first,
    # 1400 takes the title, 1700 and 1900 the mode select's choice. No picture drawn unless DRAW=" ")
    COINS="--features free_play --press 1000:8:8000 --press 1700:8:8000 --press 1900:8:8000"
    RECIPE="--features free_play --press 1000:8:8000 --press 1400:10:8000 --press 1700:10:8000 --press 1900:10:8000"; P0=2100; P1=3600; PSTEP=90
    KINDS=$(echo " $KINDS " | sed 's/ training / /') ;;
undefeat) CFG="--game games/undefeat/game.cfg ${DRAW:---no-draw}"; COIN=0; START=1400; STAGES=0
    # (a shooter: free play keeps the credits up, and with it the game goes from the warning to its start screen (about
    # frame 1300). Start at 1400 leaves it, shot at 1500 skips the tutorial and at 1600 takes the control setting; stage 1
    # from about 1800. No picture drawn unless DRAW=" ")
    COINS="--features free_play --press 1500:8:0200 --press 1600:8:0200"
    RECIPE="--features free_play --press 1400:10:8000 --press 1500:10:0200 --press 1600:10:0200"; P0=1800; P1=3600; PSTEP=90
    KINDS=$(echo " $KINDS " | sed 's/ training / /') ;;
bdrdown) CFG="--game games/bdrdown/game.cfg ${DRAW:---no-draw}"; COIN=0; START=600; STAGES=0
    # (a shooter: free play keeps the credits up and straight to the title passes the warning, so the start screen comes
    # at about frame 490. Start at 600 leaves it, shot ends the wait for player 2, the introduction and the border select;
    # stage 1 from about 1850. "versus" is the two players taking turns; "stages" a game begun at each stage
    # on each border (the seed says which: 18 of them), the odd seeds with a ship that can't be hit, so random play goes
    # through the stage, its boss and on, the even ones staying on the border at a miss. No picture drawn unless DRAW=" ")
    COINS="--features free_play,straight_to_title --press 900:8:0200 --press 1100:8:0200 --press 1300:8:0200 --press 1500:8:0200"
    RECIPE="--features free_play,straight_to_title --press 600:8:8000 --press 900:8:0200 --press 1100:8:0200 --press 1300:8:0200 --press 1500:8:0200"; P0=1900; P1=3700; PSTEP=90
    KINDS=$(echo " $KINDS " | sed 's/ training / /'); KINDS="$KINDS stages" ;;
psyvar2) CFG="--game games/psyvar2/game.cfg ${DRAW:---no-draw}"; COIN=0; START=900; STAGES=0
    # (a shooter: free play keeps the credits up and straight to the title passes the notice and the logos, so the title comes at
    # about frame 700. Start at 900 leaves it, shot takes the character and the machine; Area 0 from about 1500 (one
    # player only). "areas" is a game begun in each area on each of its courses (the seed says which, and which character),
    # three in four with a machine that can't be hit, so random play goes through the area, its boss and on. No picture
    # drawn unless DRAW=" ")
    COINS="--features free_play,straight_to_title --press 1150:6:0200 --press 1300:6:0200 --press 1450:6:0200"
    RECIPE="--features free_play,straight_to_title --press 900:8:8000 --press 1150:6:0200 --press 1300:6:0200 --press 1450:6:0200"; P0=1600; P1=3400; PSTEP=90
    KINDS=$(echo " $KINDS " | sed 's/ training / /;s/ versus / /'); KINDS="$KINDS areas" ;;
trizeal) CFG="--game games/trizeal/game.cfg ${DRAW:---no-draw}"; COIN=0; START=540; STAGES=0
    # (a shooter for one or two: free play keeps the credits up and straight to the title passes the notice and the logo, so the
    # title comes at about frame 500. Start at 540 leaves it, Start at 640 ends the launch; stage 1 from about 680. "versus" is the
    # two players together; "scenes" a game begun at each stage (the seed says which), three in four with a ship that can't be hit,
    # so random play goes through the stage, its boss and on. No picture drawn unless DRAW=" ")
    COINS="--features free_play,straight_to_title --press 640:6:8000"
    RECIPE="--features free_play,straight_to_title --press 540:8:8000 --press 640:6:8000"; P0=900; P1=2700; PSTEP=90
    KINDS=$(echo " $KINDS " | sed 's/ training / /'); KINDS="$KINDS scenes" ;;
pjustic) CFG="--game games/pjustic/game.cfg ${DRAW:---no-draw}"; COIN=0; START=2600; STAGES=10
    # (free play keeps the credits up. Start at 2600 leaves the attract for the mode select, button 1 there takes Story
    # mode, then the school, and skips the story's text and talk; the first match from about 7000. No picture drawn
    # unless DRAW=" ")
    COINS="--features free_play"
    RECIPE="--features free_play --press 2600:10:8000 $(for f in 2900 3300 3600 3900 $(seq 4500 150 6900); do printf -- '--press %s:8:0200 ' $f; done)"; P0=7100; P1=8500; PSTEP=90 ;;
cspike) CFG="--game games/cspike/game.cfg ${DRAW:---no-draw}"; COIN=0; START=1500; STAGES=0
    # (an arena shooter for one or two: free play keeps the credits up. Start at 1500 leaves the attract for the player
    # select, shot at 1700 takes the character; Mission 1 from about 2100. Infinite health and specials keep a game going
    # through the missions. "versus" is the two players together. No picture drawn unless DRAW=" ")
    COINS="--features free_play,infinite_health,infinite_specials"
    RECIPE="--features free_play --press 1500:10:8000 --press 1700:8:0200"; P0=2100; P1=3300; PSTEP=90
    KINDS=$(echo " $KINDS " | sed 's/ training / /') ;;
pstone2) CFG="--game games/pstone2/game.cfg ${DRAW:---no-draw}"; COIN=0; START=4500; STAGES=0
    # (four fighters at once: free play keeps the credits up, and with it the title from about frame 4400. Start at 4500
    # takes the player select, button 1 the character; the stage select picks for itself when its clock runs out, and the
    # battle's fight from about 7300. Its training session has no gauge: Infinite time in its place. No picture drawn
    # unless DRAW=" ")
    COINS="--features free_play"; TFEATURES=others_still
    RECIPE="--features free_play --press 4500:10:8000"; P0=4700; P1=8500; PSTEP=90 ;;
crzytaxi) CFG="--game games/crzytaxi/game.cfg ${DRAW:---no-draw}"; COIN=0; START=1600; STAGES=0
    # (a driving game for one: free play keeps the credits up. Start at 1600 leaves the attract; the gas pedal (button 1)
    # at 2000-3200 takes the course, the driver and the start; random play then drives (buttons 1-4: gas, brake, drive,
    # reverse; left and right steer) until the clock runs out. No picture drawn unless DRAW=" ")
    COINS="--features free_play $(for f in 2000 2300 2600 2900 3200; do printf -- '--press %s:10:0200 ' $f; done)"
    RECIPE="--features free_play --press 1600:10:8000 $(for f in 2000 2300 2600 2900 3200; do printf -- '--press %s:10:0200 ' $f; done)"; P0=3400; P1=6000; PSTEP=90
    KINDS=$(echo " $KINDS " | sed 's/ training / /; s/ versus / /') ;;
hotd2) CFG="--game games/hotd2/game.cfg ${DRAW:---no-draw}"; COIN=0; START=1400; STAGES=0
    # (a light-gun shooter for one or two: free play keeps the credits up. Start at 1400 takes the title; Start at 1700
    # to 2300 skips the story's opening; play from about 2400 (button 1 the trigger, button 2 a reload; random play
    # points each gun somewhere new every 12 frames). Infinite lives keeps a game going through the chapters (about
    # 60,000 frames for all six). "versus" is the two players together. No picture drawn unless DRAW=" ")
    COINS="--features free_play,infinite_lives"
    RECIPE="--features free_play --press 1400:10:8000 --press 1700:6:8000 --press 1900:6:8000 --press 2100:6:8000 --press 2300:6:8000"; P0=2400; P1=6000; PSTEP=90
    KINDS=$(echo " $KINDS " | sed 's/ training / /') ;;
lupinsho) CFG="--game games/lupinsho/game.cfg ${DRAW:---no-draw}"; COIN=0; START=2400; STAGES=0
    # (a light-gun game for one or two: free play keeps the credits up. Start at 2400 leaves the opening film; Start at 2700 to
    # 3900 skips how to play and the mission's story; the first mission from about 3400 (button 1 the trigger, button 2 a
    # reload; random play points each gun somewhere new every 12 frames). Infinite hearts keeps a game going through the
    # missions. "versus" is the two players together; "through" a game whose hearts run out, Start pressed now and then
    # (the continue screen, the game's end, a new game). No picture drawn unless DRAW=" ")
    COINS="--features free_play,infinite_hearts"
    [ "$KINDS" != "training arcade versus" ] || KINDS="$KINDS through"
    THROUGH="--feature-at 100:infinite_hearts=0 $(f=6000; while [ $f -lt $FRAMES ]; do printf -- '--press %s:6:8000 ' $f; f=$((f + 1700)); done)"
    RECIPE="--features free_play --press 2400:10:8000 --press 2700:6:8000 --press 3100:6:8000 --press 3500:6:8000 --press 3900:6:8000"; P0=4200; P1=6000; PSTEP=90
    KINDS=$(echo " $KINDS " | sed 's/ training / /') ;;
zombrvn) CFG="--game games/zombrvn/game.cfg ${DRAW:---no-draw}"; COIN=0; START=2600; STAGES=0
    # (a beat-'em-up for one or two: free play keeps the credits up. Start at 2600 leaves the attract for the character
    # select, which picks for itself when its clock runs out; Start at 3900 and 4100 skips the mail and the episode's
    # title; play from about 4300 (button 1 punches, 2 shoots). "versus" is the two players together. No picture drawn
    # unless DRAW=" ")
    COINS="--features free_play"
    RECIPE="--features free_play --press 2600:10:8000 --press 3900:10:8000 --press 4100:10:8000"; P0=4300; P1=6000; PSTEP=90
    KINDS=$(echo " $KINDS " | sed 's/ training / /') ;;
senko) CFG="--game games/senko/game.cfg ${DRAW:---no-draw}"; COIN=0; START=2500; STAGES=8
    # (a one-on-one shooter: free play keeps the credits up. Start at 2500 takes the title, button 1 at 2700 the
    # character, at 3400-3800 the mode (VS CPU) and its stage; Start at 4100 skips the tutorial. No picture drawn unless
    # DRAW=" ")
    # ("cast": a training session whose choices are button 1's, the two characters put in as the match loads: eight seeds
    # have each on both sides, the next eight with their other cartridges (up, on the cartridge's choice). The game plays
    # player 2 in three of four)
    COINS="--features free_play"; TFEATURES="infinite_meter,infinite_boss,skip_warning"
    [ "$KINDS" != "training arcade versus" ] || KINDS="$KINDS cast"
    RECIPE="--features free_play --press 2500:10:8000 --press 2700:10:0200 --press 3400:10:0200 --press 3600:10:0200 --press 3800:10:0200 --press 4100:10:8000"; P0=4300; P1=5500; PSTEP=90 ;;
vtennis2) CFG="--game games/vtennis2/game.cfg ${DRAW:---no-draw}"; COIN=0; START=2200; STAGES=0
    # (tennis for one or two: free play keeps the credits up. Start at 2200 leaves the attract for the player select,
    # which picks for itself when its clock runs out (about 2700); the first round's card, then the match from about
    # 3100. "versus" is the two players against each other. No picture drawn unless DRAW=" ")
    COINS="--features free_play"
    RECIPE="--features free_play --press 2200:10:8000 --press 2400:10:0200"; P0=3100; P1=4600; PSTEP=90
    KINDS=$(echo " $KINDS " | sed 's/ training / /') ;;
sfz3u) CFG="--game games/sfz3u/game.cfg ${DRAW:---no-draw}"; COIN=0; START=2210; STAGES=0
    # (free play keeps the credits up. Start at 2210 takes the title; light punch at 2500 the character, 2800 the ism,
    # 3100 the speed, then through the story text to the match from about 4600. No picture drawn unless DRAW=" ")
    COINS="--features free_play"
    RECIPE="--features free_play --press 2210:10:8000 --press 2500:10:0200 --press 2800:10:0200 --press 3100:10:0200"; P0=3500; P1=4400; PSTEP=150
    KINDS=$(echo " $KINDS " | sed 's/ training / /') ;;
doa2m) CFG="--game games/doa2m/game.cfg ${DRAW:---no-draw}"; COIN=0; START=1550; STAGES=0
    # (free play keeps the credits up, and straight to the title passes the I/O board's test: the title from about frame
    # 1450. Start at 1550 takes the mode select (Story mode, chosen by itself after ten seconds, or with a button), then
    # the character select. Player 2 joins only there or in a fight, so "versus" has player 2's Start again at 2500.
    # No picture drawn unless DRAW=" ")
    # ("tag": a tag battle, the mode select's fourth choice, the stick right three times; player 2 joins it too)
    COINS="--features free_play,straight_to_title"; VJOIN="--press 2500:8:8000:2"; TFEATURES=damage
    TAG="--press 1700:4:0400 --press 1720:4:0400 --press 1740:4:0400 --press 1800:6:0100"; KINDS="${KINDS} tag"
    RECIPE="--features free_play,straight_to_title --press 1550:10:8000"; P0=1700; P1=2600; PSTEP=90 ;;
vf4) CFG="--game games/vf4/game.cfg ${DRAW:---no-draw}"; COIN=0; START=900; STAGES=0
    # (free play keeps the credits up, and the title is up from about frame 650. Start at 900 takes the character
    # select, punch at 1100 the character and at 1300 Normal mode; the first round's fight from about 2400. No picture
    # drawn unless DRAW=" ")
    COINS="--features free_play"; TFEATURES=infinite_health
    RECIPE="--features free_play --press 900:10:8000 --press 1100:10:0200 --press 1300:10:0200"; P0=2400; P1=3600; PSTEP=90 ;;
kofxi) CFG="--game games/kofxi/game.cfg ${DRAW:---no-draw}"; COIN=0; START=400; STAGES=9
    # (free play drops the coins, which take the attract show to its title, and straight to the title passes the warning:
    # the title from about frame 160. Start at 400 takes the how-to-play screens, A at 600 the character select; then
    # three characters, the leader and the order (A, B and C: the random play presses them all), the first match from
    # about 2200. Player 2 joins on the how-to-play screens. No picture drawn unless DRAW=" ")
    # ("through": a game against the computer with player 1's team kept whole and the computer's worn down, so that
    # random play goes on through the matches to the last ones. The addresses: games/kofxi/src/kofxi.h, the members' health)
    # ("cast": a training session whose choices are button 1 pressed again and again, both teams' characters then changed
    # to the next six of the game's forty, hidden ones too: seven seeds have them all, and the next seven with the game playing player 2; each on the next stage.
    # The members' characters, from 0)
    COINS="--features free_play,straight_to_title,hidden_characters"; VJOIN="--press 480:8:8000:2 --press 520:8:8000:2"; KINDS="${KINDS} through cast"
    TFEATURES="infinite_meter,skill_refill,hidden_characters"; CAST="CCA4 CCC4 CCE4 CE9C CEBC CEDC"
    THROUGH="--poke 2000:8C27CCA8:70 --poke 2000:8C27CCC8:70 --poke 2000:8C27CCE8:70 --cap 2000:8C27CEA0:18 --cap 2000:8C27CEC0:18 --cap 2000:8C27CEE0:18"
    RECIPE="--features free_play,straight_to_title --press 400:10:8000 --press 600:8:0200 --press 800:8:0200 --press 860:8:0200 --press 920:8:0200 --press 1200:8:0200 --press 1500:8:0200 --press 1560:8:0040 --press 1620:8:0100"; P0=2300; P1=4000; PSTEP=90 ;;
kofnw) CFG="--game games/kofnw/game.cfg ${DRAW:---no-draw}"; COIN=0; START=2300; STAGES=8
    # (free play drops the coins, which take the opening to its title at about frame 2200. Start at 2300 takes the mode's choice;
    # then three characters and the order, the first match from about 3600. Player 2 joins on the choice screens. No picture drawn
    # unless DRAW=" ")
    # ("through" and "cast" as kofxi's: the addresses are games/kofnw/src/kofnw.h's, the health of the two who fight, and the
    # teams' characters, put in as the order's screen begins; eight seeds have the whole cast, hidden ones too, and the next
    # eight with the game playing player 2)
    COINS="--features free_play,hidden_characters"; VJOIN="--press 2380:8:8000:2 --press 2420:8:8000:2"; KINDS="${KINDS} through cast"
    TFEATURES="infinite_meter,hidden_characters"
    THROUGH="--poke 3000:8C3A7EAC:66 --cap 3000:8C3A80B4:18"
    RECIPE="--features free_play --press 2300:8:8000 $(f=2600; while [ $f -lt 3300 ]; do printf -- '--press %s:4:0200 ' $f; f=$((f + 60)); done)"; P0=3700; P1=5400; PSTEP=90 ;;
ngbc) CFG="--game games/ngbc/game.cfg ${DRAW:---no-draw}"; COIN=0; START=400; STAGES=0
    # (free play drops the coins, which take the attract show to its title, and straight to the title passes the board's
    # wait for a card reader: the title from about frame 160. Start at 400 takes the how-to-play screens; A at 1100 and 1160
    # two characters, at 1540 the order, the first match from about 2600. Player 2 joins on the how-to-play screens. No
    # picture drawn unless DRAW=" ")
    # ("through": a game against the computer with player 1's team kept whole and the computer's worn down, as kofxi's.
    # The addresses: games/ngbc/src/ngbc.h, the members' health)
    # (runs of 22,000 frames and more: the last matches, and what comes after a few two-player matches, are not reached before)
    # ("cast": a training session with its characters chosen on the select screen, four by four: the first
    # twenty-one seeds have all forty, hidden ones too. Characters changed in memory instead, as kofxi's, stop the game: it halts as the match loads)
    COINS="--features free_play,straight_to_title,hidden_characters"; VJOIN="--press 480:8:8000:2 --press 520:8:8000:2"; KINDS="${KINDS} through cast"
    TFEATURES="infinite_meter,assault_ready,hidden_characters"; PICKS=1790
    THROUGH="--poke 2000:8C340A0C:E0 --poke 2000:8C340A28:E0 --cap 2000:8C340BBC:24 --cap 2000:8C340BD8:24"
    RECIPE="--features free_play,straight_to_title --press 400:10:8000 --press 1100:8:0200 --press 1160:8:0200 --press 1540:8:0200"; P0=2600; P1=4400; PSTEP=90 ;;
rumblef) CFG="--game games/rumblef/game.cfg ${DRAW:---no-draw}"; COIN=0; START=200; STAGES=8
    # (free play drops the coins, and straight to the title leaves the logos out: the title from about frame 65. Start at
    # 200 takes How To Play, light punch at 320 passes it, and random play chooses the fighter; the first match from
    # about 1700. Player 2 joins at 300, on How To Play, as a challenger. No picture drawn unless DRAW=" ")
    # ("through": a game against the computer whose every hit takes a sixteenth of what it did and a hit on it takes
    # sixty-four times as much (the tables of what its level multiplies, kLevelHandicaps in games/rumblef/src/rumblef.h),
    # with Start pressed again and again, so that random play goes on through the matches to the ending.
    # "pair": a training session whose choices are button 1 pressed again and again, both fighters then changed to two
    # of the game's ten, Greed too: ten seeds have each on both sides. The fighters chosen: games/rumblef/src/rumblef.h)
    COINS="--features free_play,straight_to_title,greed"; VJOIN="--press 300:8:8000:2 --press 330:8:8000:2"
    [ "$KINDS" != "training arcade versus" ] || KINDS="$KINDS through pair"
    TFEATURES="infinite_meter=1,guard_refill,greed,dummy_tech=2"
    THROUGH="--feature-at 100:board_language=2 $(f=1500; while [ $f -lt $FRAMES ]; do printf -- '--press %s:6:8000 ' $f; f=$((f + 400)); done; for i in 7 B F; do printf -- '--poke 100:8C0A19F%s:3D ' $i; done; for i in 03 07 0B 0F 13; do printf -- '--poke 100:8C0A1A%s:3D ' $i; done; for i in 17 1B 1F 23 27 2B 2F 33; do printf -- '--poke 100:8C0A1A%s:3C ' $i; done)"
    RECIPE="--features free_play,straight_to_title --press 200:10:8000 --press 320:8:0200 --press 700:8:0200 --press 900:8:0200 --press 1100:8:0200"; P0=1700; P1=3400; PSTEP=90 ;;
rumblef2) CFG="--game games/rumblef2/game.cfg ${DRAW:---no-draw}"; COIN=0; START=200; STAGES=9
    # (free play drops the coins, and straight to the title leaves the logos out: the title from about frame 65. The character
    # select takes a button from about 700, the first match from about 1700. Player 2 joins at 300 as a challenger. No
    # picture drawn unless DRAW=" ")
    # ("through": a game against the computer of one short round a match, player 1's health kept and its round won held in
    # the game's own count (a round out of time with both healths full is a draw, which loses the match), with Start pressed again
    # and again, so that random play goes on through the matches to the ending: 45,000 frames or so. games/rumblef2/src/rumblef2.h)
    COINS="--features free_play,straight_to_title,hidden_characters"; VJOIN="--press 300:8:8000:2 --press 330:8:8000:2"
    [ "$KINDS" != "training arcade versus" ] || KINDS="$KINDS through"
    TFEATURES="infinite_meter=1,guard_refill,hidden_characters"
    THROUGH="--poke 1100:8C3A5AB0:1 --cap 1100:8C3A5AB4:0 --feature-at 100:infinite_health=1 --feature-at 100:board_rounds=1 --feature-at 100:board_time=1 --feature-at 100:board_level=1 $(f=1500; while [ $f -lt $FRAMES ]; do printf -- '--press %s:6:8000 ' $f; f=$((f + 400)); done)"
    RECIPE="--features free_play,straight_to_title --press 200:10:8000 --press 740:6:0200"; P0=1900; P1=3400; PSTEP=90 ;;
samsptk) CFG="--game games/samsptk/game.cfg ${DRAW:---no-draw}"; COIN=0; START=400; STAGES=12
    # (free play drops the coins, which take the attract show to its title, and straight to the title passes the warning:
    # the title from about frame 300. Start at 400 takes the character select, which takes a button from about 90 frames
    # after it comes up; then the spirit select, the map, and the first match from about 2100. Player 2 joins on the
    # character select. No picture drawn unless DRAW=" ")
    # ("through": a game against the computer with player 1's health kept full and the computer's worn down, so that random
    # play goes on through the matches to the last ones. The addresses: games/samsptk/src/samsptk.h, the players' health)
    # ("cast": a training session whose choices are button 1 pressed again and again, both characters then changed to the
    # next two of the forty-two and both spirits to the next: twenty-one seeds have every character, and the next
    # twenty-one with the game playing player 2)
    COINS="--features free_play,straight_to_title,hidden_characters${ENGLISH:+,board_language=2}"; VJOIN="--press 620:8:8000:2 --press 700:8:8000:2"
    # (ENGLISH=1: the board's own settings in English, its words other pictures)
    # (these two with the rest unless KINDS says which)
    if [ "$KINDS" = "training arcade versus" ]; then KINDS="$KINDS through cast"; fi
    # (the training session's dummy guards, breaks throws, recovers and answers: ways a player's random play seldom goes)
    TFEATURES="weapon_refill,hidden_characters${ENGLISH:+,board_language=2}"; GUARDS=",dummy_guard=1,dummy_tech=1,dummy_recovery=1,reversal"; TPLAYERS=1
    THROUGH="--feature-at 100:board_language=2 --poke 5000:8C4CBC80:C8 --cap 5000:8C4CCB94:30"
    RECIPE="--features free_play,straight_to_title --press 400:10:8000 $(for f in 700 760 820 900 960 1020 1080 1200 1300 1400; do printf -- '--press %s:6:0200 ' $f; done)"; P0=2200; P1=4000; PSTEP=90 ;;
ggisuka) CFG="--game games/ggisuka/game.cfg ${DRAW:---no-draw}"; COIN=0; START=600; STAGES=10
    # (free play takes the attract show to the title, from about frame 300; the character select from about 700, a fight from about
    # 1300. Player 2 joins on the select screen. No picture drawn unless DRAW=" ")
    # ("through": a game against the computer at its easiest, with Start pressed again and again, so that random play goes on)
    # ("cast": a training session whose choices are button 1 pressed again and again, both characters changed as they
    # are taken: ten seeds have each of the twenty, the next ten the other way round with the game playing player 2)
    COINS="--features free_play"; VJOIN="--press 800:8:8000:2 --press 860:8:8000:2"
    [ "$KINDS" != "training arcade versus" ] || KINDS="$KINDS through cast"
    TFEATURES="infinite_meter,burst_refill"; GUARDS=",dummy_guard"
    THROUGH="--feature-at 100:board_difficulty=1 $(f=2000; while [ $f -lt $FRAMES ]; do printf -- '--press %s:6:8000 ' $f; f=$((f + 400)); done)"
    RECIPE="--features free_play --press 600:8:8000"; P0=800; P1=3000; PSTEP=90 ;;
ausfache) CFG="--game games/ausfache/game.cfg ${DRAW:---no-draw}"; COIN=0; START=2000; STAGES=13
    # (free play keeps the credits, which take the attract show to the title, from about frame 1300. Start at 2000; button 1
    # twice passes how to play, and the character select is there from about 2300. Player 2 joins on it. No picture drawn unless DRAW=" ")
    # ("through": a game against the computer at its easiest, one round a match, with Start pressed again and again, so that random play
    # goes on through the matches)
    # ("cast": a training session whose choices are button 1 pressed again and again, both characters changed meanwhile
    # to two of the thirteen: thirteen seeds have each on both sides, and the next thirteen with the game playing player 2.
    # The characters chosen: games/ausfache/src/ausfache.h, the two sides)
    COINS="--features free_play --press 2200:4:0200 --press 2260:4:0200"; VJOIN="--press 2600:8:8000:2 --press 2660:8:8000:2"
    [ "$KINDS" != "training arcade versus" ] || KINDS="$KINDS through cast"
    TFEATURES="infinite_meter,guard_refill"; GUARDS=",dummy_guard"
    THROUGH="--feature-at 100:board_rounds=1 --feature-at 100:board_difficulty=1 $(f=3000; while [ $f -lt $FRAMES ]; do printf -- '--press %s:6:8000 ' $f; f=$((f + 400)); done)"
    RECIPE="--features free_play --press 2000:8:8000 --press 2200:4:0200 --press 2260:4:0200"; P0=2400; P1=5000; PSTEP=90 ;;
totd) CFG="--game games/totd/game.cfg ${DRAW:---no-draw}"; COIN=1400; START=2500; STAGES=0
    # (typed, not shot: coins, then Start and Enter through the title, the input and the mode, "ti" and "sa" on the first
    # words; from there the program types each word the game waits for, stage after stage. No picture drawn unless DRAW=" ")
    COINS="--coin 1400 --coin 1420 $(for f in 1600 1900 2200; do printf -- '--press %s:10:8000 ' $f; done)$(for f in 1750 2050 2350 2650 2950; do printf -- '--type %s:1:/ ' $f; done)--type 3150:1:ti --type 3250:1:sa --auto-type"
    RECIPE="$COINS --press 2500:10:8000"; P0=5000; P1=6500; PSTEP=90
    KINDS=$(echo " $KINDS " | sed 's/ training / /; s/ versus / /') ;;
initdexp) CFG="--game games/initdexp/game.cfg ${DRAW:---no-draw}"; COIN=0; START=2900; STAGES=0
    # (a driving game for one: Start at 2900 to 3300 takes the title, Gas (button 1) every 150 frames to 8050 the menus, whose
    # choices random play changes; the race from about 8300, Gas held from 8200. No picture drawn unless DRAW=" ")
    COINS="--features free_play --press 3100:8:8000 --press 3300:8:8000 $(for f in $(seq 3400 150 8050); do printf -- '--press %s:6:0200 ' $f; done)--press 8200:200000:0200"
    RECIPE="$COINS --press 2900:8:8000"; P0=8400; P1=9900; PSTEP=90
    KINDS=$(echo " $KINDS " | sed 's/ training / /; s/ versus / /') ;;
*) echo "explore: no recipe for $GAME"; exit 1 ;;
esac
STATICOPT=""
[ -n "$STATIC" ] && STATICOPT="--record-static $STATIC"
RUNS=$OUT/runs.list
: > $RUNS
seed=$FIRST
while [ $seed -lt $((FIRST + SEEDS)) ]; do
    stage=""
    [ $STAGES -gt 0 ] && stage=",training_stage=$((seed % (STAGES + 1)))"
    case " $KINDS " in *" training "*)
    echo "training-$seed --training --features ${TFEATURES:-infinite_meter}$stage${GUARDS:+$GUARDS=$((seed % 6))} --random $seed:0:${TPLAYERS:-3}" >> $RUNS ;; esac
    case " $KINDS " in *" arcade "*)
    echo "arcade-$seed $COINS --press $START:8:8000 --random $seed:$((START + 60)):1" >> $RUNS ;; esac
    case " $KINDS " in *" versus "*)
    echo "versus-$seed $COINS --press $START:8:8000 --press $((START + 30)):8:8000:2 ${VJOIN:-} --random $seed:$((START + 60)):3" >> $RUNS ;; esac
    case " $KINDS " in *" tag "*)
    echo "tag-$seed $COINS --press $START:8:8000 $TAG --press 2500:8:8000:2 --random $seed:1900:3" >> $RUNS ;; esac
    case " $KINDS " in *" through "*)
    echo "through-$seed $COINS --press $START:8:8000 $THROUGH --random $seed:$((START + 60)):1" >> $RUNS ;; esac
    case " $KINDS " in *" cast "*)
    if [ $GAME = senko ]; then
        n=$((seed - 1)); one=$((n % 8)); two=$(((n * 3 + 1) % 8))
        echo "cast-$seed --training --features $TFEATURES,infinite_health=2,training_stage=$((n % 8 + 1)),dummy=$([ $((n % 4)) -eq 3 ] && echo 0 || echo 7) --press 1000:4:0200 --press 1100:4:0200 --press 1200:4:0200 --press 1300:4:0200 $([ $((n / 8 % 2)) -eq 1 ] && echo --press 1050:3:2000 --press 1250:3:2000) --poke 1478:8C1CBF7F:$one:24 --poke 1478:8C1CBF80:$two:24 --random $seed:1700:3" >> $RUNS
    elif [ $GAME = samsptk ]; then
        # (each player's character and spirit, put in as the choice screens end)
        one=$(((seed - 1) * 2 % 42)); two=$((one + 1)); [ $one -gt 39 ] && one=$((one + 2)) && two=$((two + 2))
        echo "cast-$seed --training --features $TFEATURES,dummy=$(((seed - 1) / 21 % 2 * 7)) $(f=0; while [ $f -lt 2000 ]; do printf -- '--press %s:4:0200 ' $f; f=$((f + 15)); done) $(printf -- '--poke 1262:8C2BA4FC:%x:400 --poke 1262:8C2BA528:%x:400 --poke 1262:8C2BA508:%x:400 --poke 1262:8C2BA534:%x:400' $one $two $((seed % 6)) $(((seed + 3) % 6))) --random $seed:2060:3" >> $RUNS
    elif [ $GAME = ggisuka ]; then
        n=$((seed - 1)); one=$((n * 2 % 20 + 1)); two=$((one + 1))
        [ $((n / 10 % 2)) -eq 0 ] || { one=$two; two=$((one - 1)); }
        echo "cast-$seed --training --features $TFEATURES,training_stage=$((n % 10 + 1)),dummy=$((n / 10 % 2 * 7)) $(f=700; while [ $f -lt 1200 ]; do printf -- '--press %s:3:0200 ' $f; f=$((f + 15)); done) $(printf -- '--poke 735:0C221E58:%x:150 --poke 735:0C221E5A:%x:150' $one $two) --random $seed:1300:3" >> $RUNS
    elif [ $GAME = ausfache ]; then
        n=$((seed - 1)); one=$(printf %x $((n % 13 + 1))); two=$(printf %x $(((n * 5 + 4) % 13 + 1)))
        six=""
        for at in 78:$one 7C:$one; do six="$six --poke 1850:8C1960$at:450"; done
        for at in 64:$two 68:$two; do six="$six --poke 1850:8C1963$at:450"; done
        echo "cast-$seed --training --features $TFEATURES,training_stage=$((n % 13 + 1)),dummy=$((n / 13 % 2 * 7)) $(f=1880; while [ $f -lt 2500 ]; do printf -- '--press %s:3:0200 ' $f; f=$((f + 15)); done) $six --random $seed:2600:3" >> $RUNS
    elif [ $GAME = kofnw ]; then
        # (button 1 through the choices, the six characters put in between the last choice and the match)
        n=$(((seed - 1) * 6)); six=""
        for at in B8 B9 BA E8 E9 EA; do
            who=$((n % 46)); [ $who -gt 40 ] && who=$((who + 5)) # (0x29 to 0x2D are nobody)
            six="$six --poke 2425:8C3AA4$at:$(printf %x $who):170"
            n=$((n + 1))
        done
        echo "cast-$seed --training --features $TFEATURES,training_stage=$((seed % 9)),dummy=$(((seed - 1) / 8 % 2 * 7)) $(f=2300; while [ $f -lt 2700 ]; do printf -- '--press %s:3:0200 ' $f; f=$((f + 15)); done) $six --random $seed:2960:3" >> $RUNS
    elif [ -n "$PICKS" ]; then
        # (chosen with the stick, as a player does: from where the cursor starts, down the rows and left along one, then the
        # next to it; player 2's further on; from the twenty-second seed, one place further. Then button 1 through the order's
        # choice)
        n=$((seed - 1)); f=$PICKS; six=""
        press() { six="$six --press $f:3:$1"; f=$((f + 12)); }
        for side in 0 1; do
            at=$(((n + side * 10) % 21))
            i=0; while [ $i -lt $((at / 7)) ]; do press 1000; i=$((i + 1)); done
            i=0; while [ $i -lt $((at % 7 * 2 + n / 21)) ]; do press 0800; i=$((i + 1)); done
            press 0200; f=$((f + 30)); press 0800; press 0200; f=$((f + 40))
        done
        while [ $f -lt $((PICKS + 1500)) ]; do press 0200; done
        echo "cast-$seed --training --features $TFEATURES $six --random $seed:$f:3" >> $RUNS
    else
    six=""
    n=$(((seed - 1) * 6))
    for at in $CAST; do
        six="$six --poke 1200:8C27$at:$(printf %x $((n % 40))):450"
        n=$((n + 1))
    done
    echo "cast-$seed --training --features $TFEATURES,training_stage=$((seed % 10)),dummy=$(((seed - 1) / 7 % 2 * 7)) $(f=0; while [ $f -lt 2300 ]; do printf -- '--press %s:3:0200 ' $f; f=$((f + 15)); done) $six --random $seed:2340:3" >> $RUNS
    fi ;; esac
    case " $KINDS " in *" stages "*)
    echo "stages-$seed ${COINS/straight_to_title/straight_to_title,start_stage=$(((seed - 1) % 6)),start_border=$(((seed - 1) / 6 % 3 + 1)),$([ $((seed % 2)) -eq 1 ] && echo unhittable || echo keep_border)} --press $START:8:8000 --press 1800:8:0200 --press 2000:8:0200 --random $seed:2100:1" >> $RUNS ;; esac
    case " $KINDS " in *" areas "*)
    n=$((seed - 1)); aids=",unhittable,infinite_bombs"; [ $((n % 4)) -eq 3 ] && aids=",infinite_ships"
    echo "areas-$seed ${COINS/straight_to_title/straight_to_title,start_area=$((n % 7)),start_letter=$((n % 4)),start_level=$((n % 5))$aids} --press $START:8:8000 $([ $((n / 7 % 2)) -eq 1 ] && echo --press 1100:6:0400) --random $seed:1500:1" >> $RUNS ;; esac
    case " $KINDS " in *" scenes "*)
    n=$((seed - 1)); aids=",unhittable,infinite_bombs"; [ $((n % 4)) -eq 3 ] && aids=",infinite_ships"
    echo "scenes-$seed ${COINS/straight_to_title/straight_to_title,start_stage=$((n % 7))$aids} --press $START:8:8000 --random $seed:760:$((n / 7 % 3 + 1))" >> $RUNS ;; esac
    case " $KINDS " in *" pair "*)
    echo "pair-$seed --training --features $TFEATURES $(f=0; while [ $f -lt 800 ]; do printf -- '--press %s:3:0200 ' $f; f=$((f + 15)); done) --poke 465:8C3E32A8:$(((seed - 1) % 10)):150 --poke 465:8C3E32AC:$(((seed + 2) % 10)):150 --random $seed:1215:3" >> $RUNS ;; esac
    seed=$((seed + 1))
done
if [ $FIRST -eq 1 ]; then
    echo "attract" >> $RUNS
    # (the checks' recipe: tools/check.sh's frames and the frame hashes are measured over it)
    R="$RECIPE"
    f=$P0
    while [ $f -le $P1 ]; do
        R="$R --press $f:6:0200"
        f=$((f + PSTEP))
    done
    echo "recipe $R" >> $RUNS
    # (the test menu: the test switch, then the service switch steps down the items and test chooses, a few times over)
    T="--switch 3000:5:test"
    f=3200
    while [ $f -lt 9000 ]; do
        T="$T --switch $f:3:service"
        [ $((f % 1000)) -eq 0 ] && T="$T --switch $((f + 30)):3:test"
        f=$((f + 100))
    done
    echo "test $T" >> $RUNS
fi
run() {
    name=$1
    shift
    nice -n 20 ./$B/naomi-headless $CFG --roms "$ROMS" --frames $FRAMES --cpu native --record-blocks $OUT/$name.txt \
        $STATICOPT "$@" > /dev/null 2> $OUT/$name.log || true
    echo "$name: $(grep '^blocks:' $OUT/$name.log) $(wc -l < $OUT/$name.txt | tr -d ' ') new"
}
while read -r line; do
    set -- $line
    run "$@" &
    while [ "$(jobs -r | wc -l)" -ge "$JOBS" ]; do
        sleep 5
    done
done < $RUNS
wait
python3 tools/merge_blocks.py work/$GAME/blocks-explore.txt work/$GAME/blocks-explore.txt $OUT/*.txt
rm -rf $OUT
