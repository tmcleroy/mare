#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# What tells this build from every other, for build.txt beside version.txt (frontend/player_backup.h): the commit, and what is
# changed since; where there is no repository to ask (a container's copy), BUILD_ID, or the hash of the programs in FOLDER.
#   tools/release/build_id.sh [FOLDER]
set -eu
if command -v shasum > /dev/null; then sum="shasum -a 256"; else sum="sha256sum"; fi
if [ -n "${BUILD_ID:-}" ]; then echo "$BUILD_ID"; exit 0; fi
if commit=$(git -C "$(dirname "$0")" rev-parse --short=10 HEAD 2> /dev/null); then
    changed=$(git -C "$(dirname "$0")/../.." diff HEAD 2> /dev/null | $sum | cut -c1-6)
    [ -z "$(git -C "$(dirname "$0")/../.." status --porcelain --untracked-files=no 2> /dev/null)" ] || commit=$commit-$changed
    echo "$commit"
elif [ -n "${1:-}" ]; then
    echo "files-$(cd "$1" && find . -type f ! -name build.txt | LC_ALL=C sort | xargs -I{} $sum "{}" | $sum | cut -c1-10)"
else
    echo unknown
fi
