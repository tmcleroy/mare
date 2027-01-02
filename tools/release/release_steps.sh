# shellcheck shell=bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# What tools/release/release.sh does at each step, and on which machine; read by it, not run. Every step can be done twice: it is after a stop.

upper() { echo "$1" | tr '[:lower:]' '[:upper:]'; }
of() { eval "echo \"\${$(upper "$1")_$2:-}\""; }                            # of mac DIR: MAC_DIR's value
SSH="ssh -o BatchMode=yes -o ConnectTimeout=10 -o ServerAliveInterval=15 -o ServerAliveCountMax=4"
on() { # SYSTEM: the shell script on stdin, run there (Windows: in its Linux)
    case "$1" in
        windows) $SSH "$WINDOWS_SSH" "wsl -d $WINDOWS_WSL -u root -- sh -s" ;;
        *) if [ -n "$(of "$1" SSH)" ]; then $SSH "$(of "$1" SSH)" sh -s; else sh -s; fi ;;
    esac
}
put() { # SYSTEM FILE THERE
    case "$1" in
        windows) $SSH "$WINDOWS_SSH" "wsl -d $WINDOWS_WSL -u root -- dd of=$3 bs=1M status=none" < "$2" ;;
        *) if [ -n "$(of "$1" SSH)" ]; then $SSH "$(of "$1" SSH)" "cat > '$3'" < "$2"; else cat "$2" > "$3"; fi ;;
    esac
}
get() { # SYSTEM THERE FILE
    case "$1" in
        windows) $SSH "$WINDOWS_SSH" "wsl -d $WINDOWS_WSL -u root -- cat $2" < /dev/null > "$3" ;;
        *) if [ -n "$(of "$1" SSH)" ]; then $SSH "$(of "$1" SSH)" "cat '$2'" < /dev/null > "$3"; else cat "$2" > "$3"; fi ;;
    esac
}
in_place() { [ "$1" = mac ] && [ -z "$MAC_SSH" ] && [ -e "$MAC_DIR/.git" ]; } # (a worktree at the release's commit, built in as it is)
sum() { if command -v shasum > /dev/null; then shasum -a 256 "$@"; else sha256sum "$@"; fi | cut -d' ' -f1; }
archive_of() { case "$1" in mac) echo MARE-macOS.zip ;; linux) echo MARE-linux-x86_64.tar.gz ;; windows) echo MARE-windows-x64.zip ;; esac; }
# (the small ones with no game in them, tools/release/starter.sh; on the Mac with a list of their own)
starter_of() { case "$1" in mac) echo MARE-starter-macOS.zip update-macos-starter.txt ;; linux) echo MARE-starter-linux-x86_64.tar.gz ;; windows) echo MARE-starter-windows-x64.zip ;; esac; }
list_of() { case "$1" in mac) echo update-macos.txt ;; linux) echo update-linux-x86_64.txt ;; windows) echo update-windows-x64.txt ;; esac; }

about() {
    case "$1" in
        source) echo "the commit's sources onto its machine" ;;
        translations) echo "the games' translated code there, what differs" ;;
        naomi) echo "the NAOMI and Atomiswave programs" ;;
        package-old) echo "every other program, and a package numbered ${OLD_VERSION:-(OLD_VERSION)} to update from" ;;
        package) echo "the package and its update list" ;;
        rehearse) echo "rehearse.sh: first start, games, a bad and a good update" ;;
        fetch) echo "the package here, its checksum compared" ;;
    esac
}

# --- The checks ---
check_repository() {
    if [ -z "$(git status --porcelain --untracked-files=no)" ]; then ok "nothing changed since the commit"; else bad "files changed since the commit: git status"; fi
    if git branch -r --contains "$COMMIT" 2> /dev/null | grep -q .; then ok "the commit is pushed"; else bad "the commit is not pushed"; fi
    case "$VERSION" in
        *[!0-9A-Za-z.-]* | "") bad "VERSION is not a version: $VERSION" ;;
        *-dev) [ -n "$SOME" ] && note "version $VERSION" || bad "VERSION is $VERSION: the release's own number goes there" ;;
        *) ok "version $VERSION" ;;
    esac
    [ -n "${OLD_DIR:-}$OLD_VERSION" ] || bad "what would $VERSION be updated from in the rehearsal? OLD_DIR=<the last release's packages>, or OLD_VERSION=<a lower number>"
    heading=$(grep -m1 '^## ' CHANGELOG.md)
    case "$heading " in "## $VERSION "* | "## $VERSION:"* | "## $VERSION,"*) ok "the changelog begins with $VERSION" ;; *) [ -n "$SOME" ] || bad "the changelog begins with \"$heading\", not \"## $VERSION\"" ;; esac
    all=$(ls -d games/*/game.cfg naomi/games/*/game.cfg | grep -c .)
    if grep -q "^MARE plays $all arcade games" docs/TESTERS.md; then ok "docs/TESTERS.md says $all games"; else bad "docs/TESTERS.md does not say that MARE plays $all games"; fi
    checks=$STATE/checks; mkdir -p "$checks"
    tools/audit.sh > "$checks/audit" 2>&1 & a=$!
    naomi/tools/audit.sh > "$checks/audit-naomi" 2>&1 & b=$!
    python3 tools/set_list.py --check > "$checks/set-list" 2>&1 & c=$!
    tools/sync-common.sh --check > "$checks/recomp-common" 2>&1 & d=$!
    # shellcheck disable=SC2086
    MARE_CONFIGS=$ROOT python3 tools/release/release_tools.py translations "$TRANSLATIONS" $GAMES $NAOMI_GAMES > "$STATE/translations.txt" 2>&1 & e=$!
    for one in "$a audit" "$b audit-naomi" "$c set-list" "$d recomp-common"; do
        if wait "${one%% *}"; then ok "${one#* }"; else bad "${one#* }: $checks/${one#* }"; fi
    done
    wait "$e" || bad "the translations could not be read: $(tail -1 "$STATE/translations.txt")"
    missing=$(grep '^MISSING' "$STATE/translations.txt" | sed 's/^MISSING //')
    have=$(grep -c ' \(naomi/\)\{0,1\}work/' "$STATE/translations.txt")
    want=$all; [ -z "$SOME" ] || want=$(echo $GAMES $NAOMI_GAMES | wc -w | tr -d ' ')
    if [ -z "$missing" ] && [ "$have" = "$want" ]; then ok "$have games have their translated code in $TRANSLATIONS"; else bad "translated code of $have of $want games in $TRANSLATIONS"; echo "$missing" | sed '/^$/d; s/^/    /'; fi
    # (a translator changed since: its games may have to be translated again, which only whoever changed it knows)
    oldest=$(grep '/work/\| work/' "$STATE/translations.txt" | sort -k3n | head -1)
    changed=$(git log -1 --format=%ct -- translators naomi/tools/translate.py naomi/tools/translate_arm.py)
    [ -z "$oldest" ] || [ "$changed" -le "$(echo "$oldest" | cut -d' ' -f3)" ] || note "a translator was changed on $(git log -1 --format='%cd (%h)' --date=short -- translators naomi/tools/translate.py naomi/tools/translate_arm.py), after the oldest translation ($(echo "$oldest" | cut -d' ' -f4))"
    if ! command -v gh > /dev/null || ! gh auth status > /dev/null 2>&1; then
        [ -z "$UPLOAD" ] && note "gh is not signed in to GitHub: needed for the upload alone" || bad "gh is not signed in to GitHub"
    else
        [ "$(gh repo view "$REPO" --json visibility --jq .visibility 2> /dev/null)" = PUBLIC ] || note "$REPO is not public: nobody else could download a release of it, nor would a launcher see it"
        if draft=$(gh release view "v$VERSION" -R "$REPO" --json isDraft --jq .isDraft 2>/dev/null); then
            [ "$draft" = true ] || [ -n "$SOME" ] || bad "$REPO has a published release v$VERSION already"
        fi
    fi
}
# (GB a build and its rehearsal write, measured on 2026-12-30: with nothing there yet, and with an earlier build there)
needs() { case "$1$2" in macnew) echo 15 ;; mac) echo 6 ;; linuxnew) echo 30 ;; linux) echo 11 ;; windowsnew) echo 25 ;; windows) echo 11 ;; esac; }
check_machine() {
    system=$1 dir=$(of "$1" DIR) keep=$(of "$1" KEEP_FREE)
    if in_place "$system"; then
        if [ "$(git -C "$dir" rev-parse HEAD)" = "$COMMIT" ] && [ -z "$(git -C "$dir" status --porcelain --untracked-files=no)" ]; then ok "$system: builds in $dir, at this commit and clean"
        else bad "$system: $dir is a worktree at another commit, or with changes: MAC_DIR"; fi
    fi
    {
        # (what each needs there: said by the machine itself, a line for each thing that isn't there)
        cat << EOF
dir='$dir'; first=\$dir; while [ ! -d "\$first" ]; do first=\$(dirname "\$first"); done
echo "free \$(df -Pk "\$first" | awk 'END {printf "%d", \$4 / 1000000}')"
[ -d "\$dir/build" ] && [ -d "\$dir/naomi/work" ] && echo built
want() { [ -e "\$1" ] || echo "lacks \$1"; }
tool() { for t in "\$@"; do command -v "\$t" > /dev/null || echo "lacks the program \$t"; done; }
EOF
        case "$system" in
            mac) cat << EOF
export PATH=/opt/homebrew/bin:\$PATH; tool cmake ninja ccache python3 vtool codesign
want '$MAC_LIBRASHADER'; want '$MAC_SHADERS'; for r in $MAC_ROMS; do want "\$r"; done
n=\$(pgrep -x clang | grep -c .); [ "\$n" = 0 ] || echo "note \$n compilers run here now: it will be slower"
EOF
                ;;
            linux) cat << EOF
tool podman python3 pgrep; podman image exists '$LINUX_IMAGE' || echo 'lacks the image $LINUX_IMAGE'
want '$LINUX_DEPS/sdl-linux-x86_64/lib/cmake/SDL3'; want '$LINUX_DEPS/librashader-linux-x86_64/librashader.so'; want '$LINUX_SHADERS'; want '$LINUX_COUNTS'; want '$LINUX_ROMS'
for c in \$(podman ps --format '{{.Names}}' | grep -vx mare-release); do echo "note \$c runs there too: it will be slower"; done
pgrep -f '/[r]eaper SteamLaunch AppId=' > /dev/null && echo 'note something is open from Steam there: the build would stand still until it is closed'
EOF
                ;;
            windows) cat << EOF
tool cmake ninja ccache python3 curl unzip cargo x86_64-w64-mingw32-gcc; . /etc/profile.d/rust.sh 2> /dev/null
want '$WINDOWS_ROMS'; echo "free \$(df -Pk "\$(dirname '$WINDOWS_WORK')" | awk 'END {printf "%d", \$4 / 1000000}')"
powershell.exe -NoProfile -Command "Get-Process | Where-Object { \\\$_.Path -like '*\\\\Games\\\\*' } | ForEach-Object { 'lacks a free moment: ' + \\\$_.Name + ' is open there' }" < /dev/null 2> /dev/null
EOF
                ;;
        esac
        echo "echo end"
    } | on "$system" 2>&1 | tr -d '\r' > "$STATE/check-$system.txt"
    said=$STATE/check-$system.txt
    if [ "$(tail -1 "$said")" != end ]; then bad "$system: its machine did not answer: $(grep -v '^$' "$said" | head -1)"; return; fi
    lacks=$(sed -n 's/^lacks //p' "$said" | grep -v 'the program cargo')
    [ -z "$lacks" ] || while IFS= read -r line; do bad "$system: no $line"; done <<< "$lacks"
    sed -n "s/^note /note: $system: /p" "$said"
    fresh=new; ! grep -qx built "$said" || fresh=""
    need=$(($(needs "$system" "$fresh") + ${keep:-10}))
    [ -z "$SOME" ] || need=$((${keep:-10} + 3))
    while read -r free; do
        if [ "$free" -ge $need ]; then ok "$system: $free GB free, $need asked for$([ -z "$fresh" ] || echo " (nothing built there yet)")"
        else bad "$system: $free GB free; $need are needed, of which ${keep:-10} stay free"; fi
    done <<< "$(sed -n 's/^free //p' "$said")"
}

# WSL ends its Linux, and all that runs in it, soon after the last connection closes. A scheduled task of Windows' own holds it (no window, whoever
# is signed in): NAME, and the command for the Linux; no command: the task goes
windows_task() {
    script="\$ErrorActionPreference = 'Stop'; \$ProgressPreference = 'SilentlyContinue'; \$n = 'mare-release-$1'; Unregister-ScheduledTask \$n -Confirm:\$false -ErrorAction SilentlyContinue"
    [ -z "${2:-}" ] || script="$script; \$a = New-ScheduledTaskAction -Execute 'wsl.exe' -Argument '-d $WINDOWS_WSL -u root -- $2'; \$p = New-ScheduledTaskPrincipal -UserId \"\$env:COMPUTERNAME\\\$env:USERNAME\" -LogonType S4U
\$s = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit 0; Register-ScheduledTask \$n -Action \$a -Principal \$p -Settings \$s | Out-Null; Start-ScheduledTask \$n; Start-Sleep 5"
    $SSH "$WINDOWS_SSH" "powershell -NoProfile -EncodedCommand $(printf '%s' "$script" | iconv -t UTF-16LE | base64 | tr -d '\n')" < /dev/null
}

# --- A long step, run by its machine itself: started once, then only asked about ---
run_job() { # SYSTEM STEP; its script on stdin. Its time goes into STATE/<name>.seconds
    system=$1 name=$1.$2 dir=$(of "$1" DIR) keep=$(of "$1" KEEP_FREE)
    tools="python3 -I '$dir/build/jobs/release_tools.py'"
    cat > "$STATE/$name.sh"
    begin() {
        put "$system" "$STATE/$name.sh" "$dir/build/jobs/$name.sh" || return 1
        if [ "$system" = windows ]; then
            # (the task begins some seconds later: until then the last release's end would be read as this one's)
            [[ "$(echo "$tools forget '$dir' $name" | on "$system")" =~ ^(forgotten|running) ]] || return 1
            windows_task "$name" "python3 -I $dir/build/jobs/release_tools.py run $dir $name" || return 1
            for _ in 1 2 3 4 5 6 7 8 9 10; do
                [[ "$(echo "$tools state '$dir' $name" | on "$system")" =~ ^(running|done) ]] && break
                sleep 3
            done
        else
            [[ "$(echo "$tools start '$dir' $name" | on "$system")" =~ ^(started|running) ]] || return 1
        fi
        touch "$STATE/$name.started"
    }
    [ -f "$STATE/$name.started" ] || { rm -f "$STATE/$name.seconds"; begin || return 1; }
    silent=0 again=0
    while :; do
        answer=$(echo "$tools state '$dir' $name" | on "$system" 2> /dev/null | tr -d '\r')
        read -r how code seconds <<< "$(echo "$answer" | sed -n 1p)"
        free=$(echo "$answer" | sed -n 's/^free //p')
        case "$how" in
            running)
                silent=0
                if [ -n "$free" ] && [ "$free" -lt "${keep:-10}" ]; then
                    echo "$tools stop '$dir' $name; [ $system != linux ] || podman stop -t 5 mare-release" | on "$system"
                    rm -f "$STATE/$name.started"
                    echo "error: only $free GB are left on its disk, under the $keep to be kept free: stopped"; return 1
                fi ;;
            done)
                rm -f "$STATE/$name.started"
                [ "$system" != windows ] || windows_task "$name"
                get "$system" "$dir/build/jobs/$name.log" "$STATE/$name.there.log"
                tail -40 "$STATE/$name.there.log"
                [ "$code" = 0 ] || { echo "error: it ended with $code: $STATE/$name.there.log"; return 1; }
                echo "$((seconds + $(cat "$STATE/$name.seconds" 2> /dev/null || echo 0)))" > "$STATE/$name.part"; mv "$STATE/$name.part" "$STATE/$name.seconds"
                return 0 ;;
            died | none) # (its machine was switched off, or ended it: on again from what is compiled, three times at most)
                again=$((again + 1)); [ $again -le 3 ] || { echo "error: it was ended $again times on its machine"; rm -f "$STATE/$name.started"; return 1; }
                echo "$(date +%T) not there any more ($how): begun again"
                [ "$how" = none ] || echo "$((code + $(cat "$STATE/$name.seconds" 2> /dev/null || echo 0)))" > "$STATE/$name.part" && [ ! -f "$STATE/$name.part" ] || mv "$STATE/$name.part" "$STATE/$name.seconds"
                begin || return 1 ;;
            *) # (no answer: asked for half an hour)
                silent=$((silent + 1)); [ $silent -le 90 ] || { echo "error: its machine has not answered for half an hour. The job may go on there"; return 1; } ;;
        esac
        sleep "${POLL:-20}"
    done
}
settings_of() { # SYSTEM VERSION BUILD: what every build script is given, as lines of shell
    echo "set -eu; cd '$(of "$1" DIR)'"
    echo "export SDL_AUDIODRIVER=dummy SDL_MAC_BACKGROUND_APP=1 SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT=0x0001/0x0001"
    echo "export RELEASE=1 VERSION='$2' BUILD_ID='$3' UPDATE_REPO='$REPO' JOBS=$(of "$1" JOBS)"
    [ -z "$SOME" ] || echo "export GAMES='$GAMES' NAOMI_GAMES='${NAOMI_GAMES:-none}'"
    [ "$1" != mac ] || cat << EOF
export PATH=/opt/homebrew/bin:\$PATH SDL3_DIR="\$PWD/build/deps/mac/lib/cmake/SDL3" LZMA_DIR="\$PWD/build/deps/mac" LIBRASHADER='$MAC_LIBRASHADER' SHADERS='$MAC_SHADERS'
export CCACHE_DIR="\$HOME/.cache/mare/ccache/release" CCACHE_MAXSIZE=3G CCACHE_BASEDIR="\$PWD" CCACHE_NOHASHDIR=1
[ ! -e .git ] || { export CCACHE_DIR="\$HOME/.cache/mare/ccache/dev"; unset CCACHE_BASEDIR CCACHE_NOHASHDIR; }
renice 10 \$\$ > /dev/null
EOF
    [ "$1" != windows ] || cat << EOF
. /etc/profile.d/rust.sh
export CCACHE_DIR=/root/.ccache-mare-release CCACHE_MAXSIZE=8G
renice 10 \$\$ > /dev/null
EOF
}
in_container() { # the Linux build in its image, giving way to whoever plays: the lines on stdin, run in the container
    cat << EOF
cat > build/jobs/container.sh << 'END'
$(cat)
END
podman rm -f mare-release > /dev/null 2>&1 || true
tools/release/polite.sh wait
tools/release/polite.sh pause mare-release & watch=\$!
code=0
podman run --rm --name mare-release -v "\$PWD:/src" -v '$LINUX_DEPS:/deps:ro' -v '$LINUX_SHADERS:/shaders:ro' -w /src \\
    -e RELEASE -e VERSION -e BUILD_ID -e UPDATE_REPO -e JOBS -e GAMES -e NAOMI_GAMES -e CCACHE_DIR=/src/build/ccache -e CCACHE_MAXSIZE=8G \\
    -e SDL3_DIR=/deps/sdl-linux-x86_64/lib/cmake/SDL3 -e LIBRASHADER=/deps/librashader-linux-x86_64/librashader.so -e SHADERS=/shaders \\
    '$LINUX_IMAGE' nice -n 19 sh -eu build/jobs/container.sh || code=\$?
wait \$watch; [ \$code = 0 ] || exit \$code
EOF
}

# --- The steps ---
step_source() {
    dir=$(of "$1" DIR)
    if in_place "$1"; then
        mkdir -p "$dir/build/jobs" && cp tools/release/release_tools.py "$dir/build/jobs/" && echo "built where it is"; return
    fi
    [ -f "$STATE/source.tar" ] || { git archive --format=tar "$COMMIT" > "$STATE/source.$1.part" && mv "$STATE/source.$1.part" "$STATE/source.tar"; } || return 1
    echo "mkdir -p '$dir/build/jobs' '$dir/work'" | on "$1" && put "$1" tools/release/release_tools.py "$dir/build/jobs/release_tools.py" &&
        put "$1" "$STATE/source.tar" "$dir/build/jobs/source.tar" &&
        echo "cd '$dir' && python3 -I build/jobs/release_tools.py place build/jobs/source.tar . && rm build/jobs/source.tar" | on "$1"
}
step_translations() {
    dir=$(of "$1" DIR)
    there() { echo "python3 -I '$dir/build/jobs/release_tools.py' translations '$dir' $GAMES $NAOMI_GAMES" | on "$system" | tr -d '\r' | grep -v '^MISSING' | cut -d' ' -f1,4 | sort; }
    system=$1; here=$(grep -v '^MISSING' "$STATE/translations.txt" | cut -d' ' -f1,4 | sort)
    [ "$(cd "$TRANSLATIONS" && pwd -P)" != "$(cd "$dir" 2> /dev/null && pwd -P)" ] || { echo "its own"; return; }
    differ=$(comm -23 <(echo "$here") <(there) | cut -d' ' -f2)
    echo "$(echo "$differ" | grep -c .) games' translations differ there"
    if [ -n "$differ" ]; then
        parts=""
        for work in $differ; do for part in native gen sound translated; do [ ! -e "$TRANSLATIONS/$work/$part" ] || parts="$parts $work/$part"; done; done
        # shellcheck disable=SC2086
        COPYFILE_DISABLE=1 tar -czf "$STATE/translations.$1.tgz" -C "$TRANSLATIONS" $parts && put "$1" "$STATE/translations.$1.tgz" "$dir/build/jobs/translations.tgz" || return 1
        # (an older translation's files would be compiled with the new one's: the folders go first)
        echo "cd '$dir' && rm -rf $parts && tar -xzf build/jobs/translations.tgz && rm build/jobs/translations.tgz" | on "$1" || return 1
        rm -f "$STATE/translations.$1.tgz"
    fi
    [ -z "$(comm -23 <(echo "$here") <(there))" ] || { echo "error: the translations there are still not these"; return 1; }
    [ "$1" != linux ] || echo "mkdir -p '$dir/work'; cmp -s '$LINUX_COUNTS' '$dir/work/stv-counts-linux-x86_64.profdata' || cp '$LINUX_COUNTS' '$dir/work/stv-counts-linux-x86_64.profdata'" | on linux || return 1
    # (and the same number for online play, or the systems could not play each other)
    # shellcheck disable=SC2086
    python3 -I tools/online_build.py $GAMES $NAOMI_GAMES --root "$TRANSLATIONS" > "$STATE/online.$1.here" && echo "cd '$dir' && python3 -I tools/online_build.py $GAMES $NAOMI_GAMES" | on "$1" | tr -d '\r' > "$STATE/online.$1.there" || return 1
    cmp "$STATE/online.$1.here" "$STATE/online.$1.there" || { echo "error: its programs would have other online numbers than this Mac's"; return 1; }
    echo "the same translations there, and the same numbers for online play"
}
step_naomi() {
    # (NAOMI_GAMES empty in a test with some games: none)
    [ -z "$SOME" ] || [ -n "$NAOMI_GAMES" ] || { echo "none asked for"; return; }
    id=$(git rev-parse --short=10 HEAD)
    case "$1" in
        mac) { settings_of mac "$VERSION" "$id"; echo "tools/release/mac_deps.sh"; echo "naomi/tools/build_programs.sh $NAOMI_GAMES"; } ;;
        linux) { settings_of linux "$VERSION" "$id"
            echo "CMAKE_PREFIX_PATH=/deps/sdl-linux-x86_64 LDFLAGS='-static-libstdc++ -static-libgcc' naomi/tools/build_programs.sh $NAOMI_GAMES" | in_container; } ;;
    esac | run_job "$1" naomi
}
build_package() { # SYSTEM STEP VERSION BUILD FOLDER: the package and its list into build/FOLDER
    {
        settings_of "$1" "$3" "$4"
        case "$1" in
            mac) echo "tools/release/mac_deps.sh; tools/make_app.sh; tools/release/macos.sh build/app/MARE.app build/$5" ;;
            linux) echo "tools/release/linux.sh" | in_container; echo "mkdir -p build/$5; mv build/linux/$(archive_of linux) build/linux/$(starter_of linux) build/linux/$(list_of linux) build/$5/" ;;
            windows) echo "tools/release/windows.sh; mkdir -p build/$5; mv build/windows/$(archive_of windows) build/windows/$(starter_of windows) build/windows/$(list_of windows) build/$5/" ;;
        esac
    } | run_job "$1" "$2"
}
step_package_old() { build_package "$1" package-old "$OLD_VERSION" "$(git rev-parse --short=10 HEAD)-old" release-old; }
step_package() { build_package "$1" package "$VERSION" "$(git rev-parse --short=10 HEAD)" release-new; }
step_rehearse() {
    dir=$(of "$1" DIR) work=$(of "$1" DIR)/build/rehearsal roms="'$(of "$1" ROMS)'"
    [ "$1" != windows ] || work=$WINDOWS_WORK
    if [ -n "${OLD_DIR:-}" ]; then
        echo "mkdir -p '$dir/build/release-old'" | on "$1"
        for file in $(archive_of "$1") $(list_of "$1"); do put "$1" "$OLD_DIR/$file" "$dir/build/release-old/$file" || return 1; done
    fi
    {
        settings_of "$1" "$VERSION" x
        # (JOBS for the archive alone; the tests' games)
        [ -z "$SOME" ] || echo "export ONLY='$GAMES $NAOMI_GAMES' STEPS='inside update reopen'"
        if [ "$1" = mac ]; then echo "rm -rf build/rehearsal-roms; mkdir -p build/rehearsal-roms; for r in $MAC_ROMS; do ln -s \"\$r\" build/rehearsal-roms/; done"; roms=build/rehearsal-roms; fi
        cat << EOF
rm -rf '$work' '$work.interrupted' build/rehearsal-pictures
again=1
while [ -n "\$again" ]; do
    again="" code=0
EOF
        if [ "$1" = linux ]; then
            cat << EOF
    tools/release/polite.sh wait
    python3 -c 'import os, sys; os.setsid(); os.execvp(sys.argv[1], sys.argv[1:])' tools/release/rehearse.sh build/release-old/$(archive_of linux) build/release-new/$(archive_of linux) '$work' $roms & job=\$!
    tools/release/polite.sh end \$job '$work' &
    wait \$job || code=\$?
    wait
    if [ -e '$work.interrupted' ]; then again=1; rm -rf '$work' '$work.interrupted'; fi
EOF
        else
            echo "    tools/release/rehearse.sh build/release-old/$(archive_of "$1") build/release-new/$(archive_of "$1") '$work' $roms || code=\$?"
        fi
        cat << EOF
done
mkdir -p build/rehearsal-pictures
for folder in '$work' '$work/update'; do for file in "\$folder"/*.png "\$folder"/*.log; do [ ! -f "\$file" ] || cp "\$file" build/rehearsal-pictures/; done; done
[ \$code != 0 ] || rm -rf '$work'
exit \$code
EOF
    } | run_job "$1" rehearse
}
verify_package() {
    local archive list
    archive=$(archive_of "$1")
    list="$OUT/$(list_of "$1")"
    [ -s "$OUT/$archive" ] && [ -s "$list" ] &&
        grep -Fxq "version $VERSION" "$list" &&
        grep -Fxq "archive $(sum "$OUT/$archive") $(wc -c < "$OUT/$archive" | tr -d ' ') $archive" "$list" &&
        (cd "$OUT" && sum "$(list_of "$1")") | cmp -s - "$STATE/$1.manifest" &&
        (cd "$OUT" && for file in $(starter_of "$1"); do sum "$file"; done) | cmp -s - "$STATE/$1.starter" ||
        { echo "error: missing or changed $archive or update list. Retry with --again $1.fetch"; return 1; }
}
step_fetch() {
    dir=$(of "$1" DIR) archive=$(archive_of "$1") list=$(list_of "$1")
    get "$1" "$dir/build/release-new/$list" "$OUT/$list" && get "$1" "$dir/build/release-new/$archive" "$OUT/$archive.part" || return 1
    read -r _ whole size _ <<< "$(sed -n 's/^archive /archive /p' "$OUT/$list")"
    [ "$(sum "$OUT/$archive.part")" = "$whole" ] || { echo "error: $archive did not come over whole"; return 1; }
    grep -qx "version $VERSION" "$OUT/$list" || { echo "error: $list is another version's"; return 1; }
    mv "$OUT/$archive.part" "$OUT/$archive" || return 1
    (cd "$OUT" && sum "$list") > "$STATE/$1.manifest" || return 1
    for file in $(starter_of "$1"); do
        get "$1" "$dir/build/release-new/$file" "$OUT/$file.part" && [ "$(sum "$OUT/$file.part")" = "$(echo "cd '$dir/build/release-new' && { shasum -a 256 $file 2> /dev/null || sha256sum $file; }" | on "$1" | tr -d '\r' | cut -d' ' -f1)" ] ||
            { echo "error: $file did not come over whole"; return 1; }
        mv "$OUT/$file.part" "$OUT/$file" || return 1
    done
    (cd "$OUT" && for file in $(starter_of "$1"); do sum "$file"; done) > "$STATE/$1.starter" || return 1
    echo "$archive: $size bytes, $whole"
    mkdir -p "$OUT/rehearsal-$1"
    echo "cd '$dir/build/rehearsal-pictures' && tar -cf ../rehearsal-pictures.tar ." | on "$1" && get "$1" "$dir/build/rehearsal-pictures.tar" "$OUT/rehearsal-$1/all.tar" &&
        tar -xf "$OUT/rehearsal-$1/all.tar" -C "$OUT/rehearsal-$1" && rm "$OUT/rehearsal-$1/all.tar"
}

# --- What goes with the packages ---
make_text() { # release.md: test inventory, approved version notes or tester guide, then checksums
    {
        if [ -n "$SOME" ]; then
            echo "# MARE $VERSION — private test"
            echo
            echo "Only these programs are included in the test package."
            echo
            for game in $GAMES $NAOMI_GAMES; do echo "- $game"; done
        elif [ -s "docs/RELEASE-$VERSION.md" ]; then
            cat "docs/RELEASE-$VERSION.md" || return 1
        else
            awk '/^## Your ROM sets/ {exit} NR > 2' docs/TESTERS.md
            echo "[SETS.md](https://github.com/$REPO/blob/v$VERSION/docs/SETS.md) lists each game's ROM set."
            echo; echo "## What's in it"; echo
            awk '/^## / {if (seen++) exit; next} seen' CHANGELOG.md
        fi
        echo; echo "## Checksums (SHA-256)"; echo; echo '```'
        for system in $SYSTEMS; do
            set -- $(starter_of "$system")
            echo "$(sum "$OUT/$1")  $1"
            sed -n 's/^archive \([0-9a-f]*\) [0-9]* \(.*\)/\1  \2/p' "$OUT/$(list_of "$system")"
        done
        echo '```'
    } > "$OUT/release.md"
    size=$(wc -m < "$OUT/release.md" | tr -d ' ')
    [ "$size" -lt 125000 ] || { echo "error: release.md has $size characters; GitHub takes 125000"; return 1; }
    echo "The text: $OUT/release.md, $size characters."
}
upload() { # a draft: only the repository's owner sees it. Again after a stop: what is there is put there again
    [ -z "$SOME" ] || { echo "error: a package with some of the games is a test's, not a release's"; return 1; }
    for system in mac linux windows; do
        [ -f "$STATE/$system.fetch.done" ] || { echo "error: $system is not in it: a release has all three"; return 1; }
        set -- "$@" "$OUT/$(archive_of "$system")" "$OUT/$(list_of "$system")"
        for file in $(starter_of "$system"); do set -- "$@" "$OUT/$file"; done
    done
    before=""; case "$VERSION" in *-*) before=--prerelease ;; esac
    if [ "$(gh release view "v$VERSION" -R "$REPO" --json isDraft --jq .isDraft 2> /dev/null)" = true ]; then
        gh release edit "v$VERSION" -R "$REPO" --target "$COMMIT" --notes-file "$OUT/release.md" || return 1
        gh release upload "v$VERSION" -R "$REPO" --clobber "$@" || return 1
    else
        gh release create "v$VERSION" -R "$REPO" --draft $before --target "$COMMIT" --title "MARE $VERSION" --notes-file "$OUT/release.md" "$@" || return 1
    fi
    for file in "$@"; do
        there=$(gh release view "v$VERSION" -R "$REPO" --json assets --jq ".assets[] | select(.name == \"$(basename "$file")\") | .size")
        [ "$there" = "$(wc -c < "$file" | tr -d ' ')" ] || { echo "error: $(basename "$file") is not whole on GitHub"; return 1; }
    done
    echo "A draft with $# files is on GitHub, which only you see. To make it public, once you have looked at it:"
    echo "    gh release edit v$VERSION -R $REPO --draft=false"
}
