#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# A long job on a machine someone plays on gives way while anything opened from Steam, or a program in ~/Applications, runs.
#   tools/release/polite.sh open                      ends with 0 if something is open
#   tools/release/polite.sh wait                      until nothing has been open for 10 seconds
#   tools/release/polite.sh pause CONTAINER           stands the container still meanwhile, until it ends; says how long it stood
#   tools/release/polite.sh end PID FOLDER            ends process group PID and FOLDER's programs as soon as something is opened
# It stops within half a second, and goes on once nothing has been open for 10: a launcher that starts a game, or a game closed and
# another opened, is one pause. APPS: another folder than ~/Applications.
set -u
apps=${APPS:-$HOME/Applications}
# (a command line that begins with Steam's own program: not the pgrep of another watcher that runs beside this one)
open() { pgrep -f '^/[^ ]*/reaper SteamLaunch AppId=' > /dev/null || pgrep -af "^$apps/" | grep -qv mare-launcher; }
quiet() { n=0; while [ $n -lt 20 ]; do if open; then n=0; else n=$((n + 1)); fi; sleep 0.5; done; }
case "${1:-}" in
    open) open ;;
    wait) if open; then echo "waiting: something is open here"; quiet; fi ;;
    pause)
        stood=0
        there() { [ "$(podman inspect -f '{{.State.Status}}' "$2" 2> /dev/null)" = "$1" ]; }
        n=0; while ! there running "$2" && [ $n -lt 60 ]; do n=$((n + 1)); sleep 0.5; done
        while there running "$2"; do
            if open && podman pause "$2" > /dev/null; then
                since=$(date +%s); echo "$(date +%T) stands still: something was opened"
                quiet
                podman unpause "$2" > /dev/null; stood=$((stood + $(date +%s) - since)); echo "$(date +%T) goes on"
            fi
            sleep 0.5
        done
        echo "stood still for $stood seconds" ;;
    end)
        while kill -0 "$2" 2> /dev/null; do
            if open; then
                echo "$(date +%T) ended: something was opened"
                touch "$3.interrupted"; kill -TERM "-$2" 2> /dev/null; pkill -f "^$3/"; exit 0
            fi
            sleep 0.5
        done ;;
    *) sed -n '5,11s/^# \{0,1\}//p' "$0"; exit 2 ;;
esac
