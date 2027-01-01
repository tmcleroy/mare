#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# A whole release in one command: checks, every system's build on the machine it belongs to, the update lists, each package rehearsed,
# the draft of its text. docs/RELEASING.md has the how and the times.
#   tools/release/release.sh                 a dry run: the checks for real, the rest only said, with how long each step takes
#   tools/release/release.sh --go            makes it: build/release/<version>/. Nothing is put online
#   --systems "mac linux windows"            those alone
#   --again "linux.package mac.rehearse"     those steps once more, with what comes after them, though they are done
#   --upload-to-github v<version>            with --go, after every step is done: a DRAFT release on GitHub, which only you see. Making it
#                                            public is one more command, which this says and never runs
# Started again after a stop, it goes on where it was: a finished step is not done again, a build still running on its machine is waited
# for, and a build that was stopped compiles only what is missing. A new commit begins again, but keeps everything compiled.
# The version and the changelog's heading are the repository's (VERSION, CHANGELOG.md). The machines: ~/.config/mare/release.conf
# (release.conf.example). For a test: GAMES="a b" NAOMI_GAMES="c d" makes packages with those games alone, which can't be uploaded.
#   OLD_DIR=<the packages of the version before, with their update lists>: what the rehearsal updates from. Without it a package of the
#   same games with an older number (OLD_VERSION) is made first, which a first release needs.
set -u
cd "$(dirname "$0")/../.." || exit 1
ROOT=$PWD
TOOLS=${RELEASE_TOOLS:-$ROOT/tools/release/release_steps.sh} # (another file: tools/release/try_release.sh's stand-ins)
usage() { sed -n '4,20s/^# \{0,1\}//p' "$0"; exit 2; }
GO="" SYSTEMS="mac linux windows" AGAIN="" UPLOAD=""
while [ $# -gt 0 ]; do
    case "$1" in
        --go) GO=1 ;;
        --systems) SYSTEMS=${2:?}; shift ;;
        --again) AGAIN=${2:?}; shift ;;
        --upload-to-github) UPLOAD=${2:?}; shift ;;
        *) usage ;;
    esac
    shift
done
CONF=${RELEASE_CONF:-$HOME/.config/mare/release.conf}
[ -f "$CONF" ] || { echo "error: no $CONF: copy tools/release/release.conf.example there and fill it in" >&2; exit 1; }
# shellcheck source=/dev/null
. "$CONF"
VERSION=$(cat VERSION)
GAMES=${GAMES:-} NAOMI_GAMES=${NAOMI_GAMES:-}
SOME=""; [ -z "$GAMES$NAOMI_GAMES" ] || SOME=1
[ -z "$SOME" ] || VERSION=${TEST_VERSION:-0.0.1-test.1} # (never the release's own number)
[ -z "$NAOMI_GAMES" ] || [ -n "$GAMES" ] || { echo "error: GAMES: one at least with NAOMI_GAMES" >&2; exit 2; }
COMMIT=$(git rev-parse HEAD)
REPO=${UPDATE_REPO:-tmcleroy/mare}
if [ -z "${OLD_VERSION:-}" ]; then case "$VERSION" in *-*.[1-9]*) OLD_VERSION=${VERSION%.*}.0 ;; *) OLD_VERSION="" ;; esac; fi
OUT=$ROOT/build/release/$VERSION${SOME:+-some-games}
STATE=$OUT/steps/$(git rev-parse --short=10 HEAD)
TIMES=$ROOT/build/release/times.tsv # (what each step took here, the last time)
[[ "$VERSION" =~ ^[0-9]+[.][0-9]+[.][0-9]+(-[a-zA-Z0-9]+([.][a-zA-Z0-9]+)*)?$ ]] || { echo "error: invalid version"; exit 2; }
mkdir -p "$STATE" || exit 1
clock() { printf '%d:%02d:%02d' $(($1 / 3600)) $(($1 / 60 % 60)) $(($1 % 60)); }
say() { echo "$(date +%T)  $*"; }
# shellcheck source=tools/release/release_steps.sh
. "$TOOLS"

seen=""
for system in $SYSTEMS; do
    case " $seen " in *" $system "*) echo "error: repeated system $system"; exit 2 ;; esac
    seen="$seen $system"
    case "$system" in mac | linux | windows) ;; *) echo "error: no system called $system" >&2; exit 2 ;; esac
    [ -n "$(of "$system" DIR)" ] || { echo "error: $CONF has no $(upper "$system")_DIR" >&2; exit 1; }
done
[ -n "$seen" ] || { echo "error: no systems selected"; exit 2; }
case "$UPLOAD" in "" | "v$VERSION") ;; *) echo "error: this is v$VERSION, not $UPLOAD" >&2; exit 2 ;; esac
[ -z "$UPLOAD" ] || [ -n "$GO" ] || { echo "error: --upload-to-github goes with --go" >&2; exit 2; }

if [ -n "$UPLOAD" ]; then
    [ -z "$SOME" ] && [ "$seen" = " mac linux windows" ] || { echo "error: upload needs the full default release"; exit 2; }
fi
# How long a step took the last time: here, or as measured when this was written (times.tsv)
took() { cat tools/release/times.tsv "$TIMES" 2> /dev/null | awk -F'\t' -v s="$1" '$1 == s {t = $2} END {print t + 0}'; }
steps_of() { # (in order; each needs those before it)
    echo "source translations"
    [ "$1" = windows ] || echo naomi # (windows.sh makes them itself)
    [ -n "${OLD_DIR:-}" ] || echo package-old
    echo "package rehearse fetch"
}

for name in $AGAIN; do
    case " $SYSTEMS " in *" ${name%%.*} "*) ;; *) echo "error: unselected system in $name"; exit 2 ;; esac
    [[ "$name" == *.* ]] && steps_of "${name%%.*}" | tr " " "\n" | grep -Fxq -- "${name#*.}" || { echo "error: no step called $name"; exit 2; }
done

# The checks write the translation inventory. Never replace it during another run.
if ! mkdir "$OUT/running" 2> /dev/null; then
    [ -s "$OUT/running/pid" ] || { echo "error: release lock $OUT/running has no owner yet"; exit 1; }
    if kill -0 "$(cat "$OUT/running/pid" 2> /dev/null)" 2> /dev/null; then echo "error: this release is being made already, by process $(cat "$OUT/running/pid")" >&2; exit 1; fi
fi
echo $$ > "$OUT/running/pid"
children=""
cleanup() { rm -rf "$OUT/running"; }
# (stopped here, the builds on the machines go on, and the next start finds them)
# shellcheck disable=SC2086
trap 'trap - INT TERM; [ -z "$children" ] || kill $children 2> /dev/null; echo; echo "Stopped. A build that runs on its machine goes on; start this again to go on from here."; exit 130' INT TERM
trap cleanup EXIT
# --- The checks: all of them, whatever the first says ---
problems=0
ok() { echo "ok: $*"; }
bad() { echo "NOT READY: $*"; problems=$((problems + 1)); }
note() { echo "note: $*"; }
echo "== MARE $VERSION, commit $(git rev-parse --short=10 HEAD), for: $SYSTEMS${SOME:+ (a test with some games: $GAMES $NAOMI_GAMES)}"
began=$(date +%s)
check_repository
if [ -n "${OLD_DIR:-}" ]; then
    for system in $SYSTEMS; do
        for asset in "$(archive_of "$system")" "$(list_of "$system")"; do
            [ -s "$OLD_DIR/$asset" ] || bad "missing $OLD_DIR/$asset"
        done
    done
fi
for system in $SYSTEMS; do check_machine "$system"; done
echo "checked in $(clock $(($(date +%s) - began)))"

# --- The plan ---
again() { # (a step asked for again takes what comes after it along)
    for name in $AGAIN; do
        system=${name%%.*} step=${name#*.} found=""
        for s in $(steps_of "$system"); do
            [ "$s" != "$step" ] || found=1
            [ -z "$found" ] || rm -f "$STATE/$system.$s.done" "$STATE/$system.$s.started"
        done
        [ -n "$found" ] || { echo "error: no step called $name" >&2; exit 2; }
    done
}
# A previous success only applies to the same translations, settings and
# rehearsal inputs. Hash content, not the translation files' timestamps.
identity=$({
    echo "$COMMIT $VERSION $OLD_VERSION ${OLD_DIR:-} $REPO $GAMES $NAOMI_GAMES"
    sum "$CONF"
    awk '{print $1, $4}' "$STATE/translations.txt"
} | sum)
if [ "$problems" = 0 ] && [ -n "$GO" ]; then
    if [ -n "$AGAIN" ] && compgen -G "$STATE/*.started" >/dev/null; then
        echo "error: resume unfinished jobs before asking for --again"
        exit 1
    fi
    if [ "$(cat "$STATE/inputs" 2>/dev/null)" != "$identity" ]; then
        if compgen -G "$STATE/*.started" >/dev/null; then
            echo "error: inputs changed while a job was unfinished. Resume with its original inputs first."
            exit 1
        fi
        rm -f "$STATE"/*.done "$STATE"/*.seconds
        echo "$identity" > "$STATE/inputs" || exit 1
    fi
    again
fi
echo
echo "== The steps (each system's one after another, the systems beside each other)"
longest=0 untimed=0
for system in $SYSTEMS; do
    total=0 unknown=0
    for step in $(steps_of "$system"); do
        name=$system.$step
        if [ -f "$STATE/$name.done" ] && [ "$(cat "$STATE/inputs" 2>/dev/null)" = "$identity" ]; then
            printf '  %-22s done, in %s\n' "$name" "$(clock "$(cat "$STATE/$name.done")")"
        else
            t=$(took "$name"); [ "$t" != 0 ] || { untimed=1; unknown=1; }; total=$((total + t))
            printf '  %-22s %9s  %s\n' "$name" "$([ "$t" = 0 ] && echo "not timed" || clock "$t")" "$(about "$step")"
        fi
    done
    if [ "$unknown" = 1 ]; then echo "  $system: time remaining unknown"; else echo "  $system: $(clock $total) to go"; fi
    [ $total -le $longest ] || longest=$total
done
echo "  then the text and the list of checksums$([ -z "$UPLOAD" ] || echo ", and a draft release on GitHub")"
if [ "$untimed" = 1 ]; then echo "Total unknown. Some steps have no recorded time."
else echo "About $(clock $longest) in all, by the slowest system."; fi
if [ -z "$GO" ]; then
    echo
    if [ $problems = 0 ]; then echo "A dry run: nothing was made. Ready: tools/release/release.sh --go"; else echo "A dry run: nothing was made. $problems not ready."; exit 1; fi
    exit 0
fi
[ $problems = 0 ] || { echo "Not begun: $problems not ready."; exit 1; }

# --- The work ---
chain() {
    system=$1
    for step in $(steps_of "$system"); do
        name=$system.$step
        [ ! -f "$STATE/$name.done" ] || continue
        # (a step its machine does by itself says its own time, STATE/<name>.seconds: a stop of this script isn't in it)
        say "$name: $(about "$step")"
        start=$(date +%s);
        if ! "step_$(echo "$step" | tr - _)" "$system" >> "$STATE/$name.log" 2>&1; then
            say "$name FAILED after $(clock $(($(date +%s) - start))): $STATE/$name.log"
            grep -v '^$' "$STATE/$name.log" | tail -4 | sed 's/^/          /'
            return 1
        fi
        t=$(($(date +%s) - start)); [ ! -s "$STATE/$name.seconds" ] || t=$(cat "$STATE/$name.seconds")
        echo "$t" > "$STATE/$name.done"
        [ -n "$SOME" ] || printf '%s\t%s\t%s\n' "$name" "$t" "$(date +%F)" >> "$TIMES"
        say "$name done, in $(clock "$t")"
    done
}
echo
began=$(date +%s)
for system in $SYSTEMS; do chain "$system" & children="$children $!"; done
failed=0
for child in $children; do wait "$child" || failed=$((failed + 1)); done
children=""
echo
for system in $SYSTEMS; do
    for step in $(steps_of "$system"); do
        name=$system.$step
        if [ -f "$STATE/$name.done" ]; then printf '  %-22s %s\n' "$name" "$(clock "$(cat "$STATE/$name.done")")"; else printf '  %-22s not done\n' "$name"; fi
    done
done
echo "This start took $(clock $(($(date +%s) - began)))."
[ $failed = 0 ] || { echo "$failed of the systems did not get through. Once it is put right, start this again: what is done stays done."; exit 1; }
start=$(date +%s)
for system in $SYSTEMS; do verify_package "$system" || exit 1; done
make_text || exit 1
say "Checksums and text done in $(clock $(($(date +%s) - start)))"
echo "Ready in $OUT: look at rehearsal-*/*.png and release.md."
[ -n "$UPLOAD" ] || { echo "Nothing was put online."; exit 0; }
start=$(date +%s)
upload || exit 1
say "Draft uploaded in $(clock $(($(date +%s) - start)))"
