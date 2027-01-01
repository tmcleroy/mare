#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# A finished binary can say 13 even though an archive member needs a newer Mac.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"
for v in 13 14; do
    echo "int value$v(void) { return $v; }" | nice clang -mmacosx-version-min=$v.0 -x c -c - -o "$v.o"
done
ar -rcs good.a 13.o
ar -rcs mixed.a 13.o 14.o
cat > build.ninja <<'END'
rule link
  command = cc $in -o $out
build good: link good.a
build bad: link mixed.a
build missing: link absent.a
END
"$here/check_macos.sh" . good
for test in bad missing; do
    if "$here/check_macos.sh" . "$test" > "$test.log" 2>&1; then exit 1; fi
    cat "$test.log"
done
grep -Fq 'mixed.a(14.o)' bad.log
grep -Fq 'absent.a' missing.log
echo "ok: refused both the newer member and the missing input"
