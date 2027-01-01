#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# tools/release/release.sh tried on this machine in some two minutes, with stand-ins: no game built, no other machine, nothing on the network. The
# machines are folders here and gh a script that writes down what it is asked; the jobs, the copying, the stops and the going on are the real ones.
#   tools/release/try_release.sh [WORK]
set -u
cd "$(dirname "$0")/../.." || exit 1
ROOT=$PWD
export COPYFILE_DISABLE=1 # (a Mac's tar adds files of its own)
work=${1:-$(mktemp -d)}
mkdir -p "$work" || exit 1
work=$(cd "$work" && pwd) || exit 1
[ -z "$(ls -A "$work")" ] || { echo "error: use a new empty folder"; exit 1; }
mkdir "$work/bin" || exit 1
version=9.9.9-try.1
out=$ROOT/build/release/$version
[ ! -e "$out" ] || { echo "error: test output exists: $out"; exit 1; }
trap 'rm -rf "$out"' EXIT
failed=0
ok() { echo "ok: $*"; }
bad() { echo "FAILED: $*"; failed=$((failed + 1)); }
has() { if grep -qF -- "$2" "$1"; then ok "$3"; else bad "$3: no \"$2\" in $1"; fi; }
no() { if grep -qF -- "$2" "$1"; then bad "$3: \"$2\" in $1"; else ok "$3"; fi; }

cat > "$work/conf" << EOF
TRANSLATIONS=$work/translations
MAC_SSH= MAC_DIR=$work/mac MAC_JOBS=1 MAC_KEEP_FREE=1 MAC_ROMS=/none
LINUX_SSH= LINUX_DIR=$work/linux LINUX_JOBS=1 LINUX_KEEP_FREE=1 LINUX_COUNTS=$work/counts LINUX_ROMS=/none
WINDOWS_SSH= WINDOWS_DIR=$work/windows WINDOWS_JOBS=1 WINDOWS_KEEP_FREE=1 WINDOWS_ROMS=/none WINDOWS_WORK=$work/windows/build/rehearsal
EOF
echo counts > "$work/counts"
for cfg in games/*/game.cfg naomi/games/*/game.cfg; do
    id=$(basename "$(dirname "$cfg")")
    case "$cfg" in naomi/*) d=$work/translations/naomi/work/$id; mkdir -p "$d/gen" "$d/sound"; echo "// $id" | tee "$d/gen/a.cpp" > "$d/sound/a.cpp"; touch "$d/translated" ;;
        *) d=$work/translations/work/$id; mkdir -p "$d/native"; echo "// $id" > "$d/native/a.cpp" ;; esac
done
# The steps: the real ones, but for what the machines and the compilers do
cat > "$work/steps.sh" << 'EOF'
. "$ROOT/tools/release/release_steps.sh"
VERSION=9.9.9-try.1 OLD_VERSION=9.9.9-try.0 OUT=$ROOT/build/release/9.9.9-try.1 STATE=$ROOT/build/release/9.9.9-try.1/steps/try TIMES=$ROOT/build/release/9.9.9-try.1/times.tsv
mkdir -p "$STATE"
SSH=false
on() { sh -s; }
put() { cat "$2" > "$3"; }
get() { cat "$2" > "$3"; }
windows_task() { [ -z "${2:-}" ] || echo "${2/ run / start }" | sh; }
check_repository() { python3 tools/release/release_tools.py translations "$TRANSLATIONS" > /dev/null; MARE_CONFIGS=$ROOT python3 tools/release/release_tools.py translations "$TRANSLATIONS" > "$STATE/translations.txt"; }
check_machine() { ok "$1: a stand-in"; }
step_naomi() { { echo "cd '$(of "$1" DIR)'; echo naomi >> runs.txt; sleep 1"; } | run_job "$1" naomi; }
build_package() {
    cat << END | run_job "$1" "$2"
cd '$(of "$1" DIR)'; echo "$2" >> runs.txt; sleep ${WAIT:-2}
[ ! -f fail-$2 ] || { echo "the compiler says no"; exit 3; }
mkdir -p build/$5 stage/MARE; echo "$3" > stage/MARE/version.txt
python3 recomp-common/launcher/make_update.py stage/MARE build/$5/$(archive_of "$1") --platform $(list_of "$1" | sed 's/update-//; s/.txt//') --version $3
for file in $(starter_of "$1"); do echo "$3 starter" > build/$5/\$file; done
END
}
step_rehearse() { echo "cd '$(of "$1" DIR)'; echo rehearse >> runs.txt; mkdir -p build/rehearsal-pictures; echo picture > build/rehearsal-pictures/a.png" | run_job "$1" rehearse; }
EOF
cat > "$work/bin/gh" << EOF
#!/bin/sh
echo "\$*" >> "$work/gh.txt"
case "\$*" in
    *"--json isDraft"*) [ -f "$work/draft" ] && echo true ;;
    *"release create"*) touch "$work/draft" ;;
    *"--json assets"*) for f in "$out"/MARE-* "$out"/update-*.txt; do case "\$*" in *"\\"\$(basename "\$f")\\""*) wc -c < "\$f" | tr -d ' ' ;; esac; done ;;
esac
exit 0
EOF
chmod +x "$work/bin/gh"
export RELEASE_CONF=$work/conf RELEASE_TOOLS=$work/steps.sh PATH="$work/bin:$PATH" POLL=1
run() { log=$work/$1.txt; shift; "$ROOT/tools/release/release.sh" "$@" > "$log" 2>&1; }
runs() { grep -cx "$2" "$work/$1/runs.txt" 2> /dev/null || true; }

run dry; has "$work/dry.txt" "A dry run: nothing was made." "a dry run says so"
[ ! -e "$work/mac" ] && [ ! -e "$work/gh.txt" ] && ok "and makes nothing" || bad "the dry run made something"

# Stopped in the middle of a build: the builds go on by themselves, and are found again
WAIT=8 "$ROOT/tools/release/release.sh" --go > "$work/stopped.txt" 2>&1 & release=$!
n=0; while [ "$(runs mac package-old)" != 1 ] && [ $n -lt 60 ]; do sleep 1; n=$((n + 1)); done
run second --go; has "$work/second.txt" "is being made already" "a second one beside it is refused"
kill -TERM $release; wait $release
has "$work/stopped.txt" "Stopped." "a stop is said"
touch "$work/linux/fail-package"
run on --go
[ "$(runs mac package-old)" = 1 ] && ok "the build that ran on was waited for, not begun again" || bad "the build was begun $(runs mac package-old) times"
has "$work/on.txt" "linux.package FAILED" "a failure is said"
has "$work/on.txt" "the compiler says no" "with what the compiler said"
has "$work/on.txt" "mac.fetch done" "and the other systems get to their end"
no "$work/on.txt" "Ready in" "but there is no release"

rm "$work/linux/fail-package"
run mended --go; has "$work/mended.txt" "Nothing was put online." "put right, it goes on to the end"
[ "$(runs linux package)$(runs mac package)$(runs linux naomi)" = 211 ] && ok "only what failed was done again" || bad "done again: $(tr '\n' ' ' < "$work/linux/runs.txt")"
has "$out/release.md" "MARE-windows-x64.zip" "the text has every package's checksum"
[ ! -e "$work/gh.txt" ] || no "$work/gh.txt" "release create" "no word to GitHub so far"

# A job whose machine was switched off
echo "sleep 60" > "$work/mac/build/jobs/gone.sh"
tools="python3 $work/mac/build/jobs/release_tools.py"
$tools start "$work/mac" gone > /dev/null; sleep 1; $tools state "$work/mac" gone > "$work/gone1.txt"
$tools start "$work/mac" gone > "$work/gone2.txt"; $tools stop "$work/mac" gone > /dev/null; sleep 1; $tools state "$work/mac" gone > "$work/gone3.txt"
has "$work/gone1.txt" running "a job runs by itself"; has "$work/gone2.txt" "running already" "and is not started twice"; has "$work/gone3.txt" died "one that was ended is known"

# The sources: only what changed is written, what is gone goes, anything else stays
mkdir -p "$work/src/a" "$work/tree/work"; echo 1 > "$work/src/a/one"; echo 2 > "$work/src/two"; echo mine > "$work/tree/work/mine"
tar -cf "$work/1.tar" -C "$work/src" a two; python3 tools/release/release_tools.py place "$work/1.tar" "$work/tree" > /dev/null
rm "$work/src/two"; echo 3 > "$work/src/three"; tar -cf "$work/2.tar" -C "$work/src" a three
python3 tools/release/release_tools.py place "$work/2.tar" "$work/tree" > "$work/place.txt"
has "$work/place.txt" "2 source files: 1 new or changed, 1 taken away" "only the sources that differ are written"
[ -f "$work/tree/work/mine" ] && ok "and nobody else's file is touched" || bad "a file of someone else's is gone"

# A changed translation goes to every machine whole, the older one's files gone
id=tekken3; rm "$work/translations/work/$id/native/a.cpp"; echo "// new" > "$work/translations/work/$id/native/b.cpp"
run again --go
[ -f "$work/mac/work/$id/native/b.cpp" ] && [ ! -e "$work/mac/work/$id/native/a.cpp" ] && [ "$(runs mac package)" = 2 ] && ok "a translation changed: sent, and what comes after done again" || bad "the changed translation"

run partial --systems mac --go --upload-to-github v$version
has "$work/partial.txt" "full default release" "a partial release cannot be uploaded"
echo broken >> "$out/update-macos.txt"
run corrupt --go
has "$work/corrupt.txt" "missing or changed" "a changed list stops a resumed release"
run repair --go --again mac.fetch
has "$work/repair.txt" "Nothing was put online" "fetch repairs the list"
run wrong --go --upload-to-github v1.0; has "$work/wrong.txt" "not v1.0" "an upload of another version is refused"
run alone --upload-to-github v$version; has "$work/alone.txt" "goes with --go" "and one without --go"
run upload --go --upload-to-github v$version
has "$work/upload.txt" "A draft with 10 files" "the upload makes a draft with the ten files: each system's two packages and its list, and the Mac starter's own list"
has "$work/gh.txt" "release create v$version -R tmcleroy/mare --draft --prerelease" "a draft, and a pre-release"
run resume_upload --go --upload-to-github v$version
has "$work/gh.txt" "release upload v$version" "resumes a draft"
no "$work/gh.txt" "--draft=false" "it does not make it public"
echo; if [ $failed = 0 ]; then echo "release.sh: nothing failed"; else echo "release.sh: $failed failed (see $work)"; exit 1; fi
