#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# Everything the programs of a Mac build are linked from is made for the macOS the app says it needs, or an older one. The finished program says
# only what it was linked for: a library's objects made for a newer macOS are in it all the same, and may ask for what the older one hasn't.
#   tools/release/check_macos.sh BUILD_FOLDER [TARGETS...]       (ends with an error, and names them, if any is newer)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
exec python3 "$here/check_macos.py" "$@"
