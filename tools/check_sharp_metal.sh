#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# BIN=build/m tools/check_sharp_metal.sh path/to/starglad.zip
# On a remote Mac, even an empty Metal queue can wait seconds with the screen off.
# Wake the display for this check only. Let each run drain before starting another.
set -eu
: "${BIN:?Set BIN to the directory containing starglad and sharp_gpu_test}"
rom=${1:?Pass the Star Gladiator ROM path}
if [[ $OSTYPE != darwin* || ! -f $rom || ! -x $BIN/starglad || ! -x $BIN/sharp_gpu_test ]]; then
    echo "Requires macOS, the ROM file and both test programs." >&2
    exit 1
fi
if [[ ${2-} != awake ]]; then
    exec caffeinate -du -t 600 bash "$0" "$rom" awake
fi
out=$(mktemp -d "${TMPDIR:-/tmp}/sharp-metal.XXXXXX")
echo "Evidence in $out"
export MARE_HOME=$out MARE_CLOCK=1798000000 MARE_HIDDEN_WINDOW=1 MARE_SHARP_TRACE=1
export SDL_GPU_DRIVER=metal SDL_MAC_BACKGROUND_APP=1 SDL_AUDIO_DRIVER=dummy SDL_AUDIODRIVER=dummy
export SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT=0x0001/0x0001 SDL_JOYSTICK_HIDAPI=0 SDL_JOYSTICK_MFI=0 SDL_JOYSTICK_IOKIT=0
unset MARE_SHARP_CPU
# Actual enlarged pixels versus the software drawing, including overlapping copies.
"$BIN/sharp_gpu_test" > "$out/pixels" 2>&1 || { tail "$out/pixels"; exit 1; }
grep -q 'gpu: metal' "$out/pixels"
args=(--roms "$rom" --mute --window-size 1280x960 --frames 4400)
for ((f=1610;f<=1750;f+=20)); do args+=(--system "$f:6:4"); done
args+=(--system 1800:6:16 --system 1860:6:32 --system 1940:6:32)
for ((f=2010;f<2800;f+=80)); do args+=(--press "$f:6:16" --press "$f:6:16:2"); done
for ((f=2800;f<4400;f+=200)); do
    args+=(--press "$f:28:4" --press "$((f+5)):28:8:2" --press "$((f+45)):6:16"
           --press "$((f+60)):25:8" --press "$((f+70)):25:4:2" --press "$((f+150)):6:32:2")
done
# These hashes check which board picture was shown, independently of scale.
play() {
    local dir=$out/$1
    mkdir -p "$dir/saves"
    MARE_HOME=$dir MARE_FRAME_LOG=$dir/frames "$BIN/starglad" "${args[@]}" --saves "$dir/saves" \
        --settings "$dir/settings.ini" --picture-log "$dir/hash" --features \
        "run_ahead=1,-early_frame,one_frame_less=1,-draw_at_once,-newest_controls,-rewind,-input_lag,internal_resolution=$2" \
        "${@:3}" > "$dir/log" 2>&1 || { tail "$dir/log"; exit 1; }
    [[ $(wc -l < "$dir/hash") -eq 4400 ]]
    if grep -E 'NOT TRANSLATED|sharp: .*software' "$dir/log"; then exit 1; fi
}
play reference off --software
for i in 1 2 3 4 5; do
    play "$i" 4x
    grep -q 'gpu: metal' "$out/$i/log"
    grep -q 'sharp: GPU 2048x960' "$out/$i/log"
    grep -q 'Run-ahead=1 frame.*One frame less=On.*Larger picture now=4x' "$out/$i/log"
    # A recovered stall would still produce the right hashes. Check elapsed time too.
    awk 'NR > 1 && $(NF-1) - last >= 3000 {print "Stall at frame", $1; exit 1}
         {last = $(NF-1)} END {if (NR != 4400) exit 1}' "$out/$i/frames"
    cmp "$out/reference/hash" "$out/$i/hash"
    echo "Metal $i/5 matched all 4400 pictures"
done
