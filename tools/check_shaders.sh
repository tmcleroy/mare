#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#
# A release's shader folder has every preset the Display page's Shader names, in both programs (kShaderPresets in
# frontend/main.cpp and naomi/port/main.cpp): a folder made before a preset was added (naomi/tools/librashader.sh keeps
# it) would leave that choice drawing nothing. The same for every file a preset uses, followed to the last one: the
# presets alone, copied into an older folder, load nothing either. Run by tools/make_app.sh and tools/release/{linux,windows}.sh:
#   tools/check_shaders.sh FOLDER
set -eu
cd "$(dirname "$0")/.."
folder=${1:?usage: tools/check_shaders.sh FOLDER}
missing=$(python3 - "$folder" <<'PY'
import os, re, sys
folder = sys.argv[1]
names = []
for source in ("frontend/main.cpp", "naomi/port/main.cpp"):
    with open(source) as f:
        table = re.search(r"kShaderPresets\[\] = \{(.*?)\};", f.read(), re.S).group(1)
    names += re.findall(r'"([^"]+)"', table)
sys.path.insert(0, "naomi/tools")
from shaders import uses # (as the folder is made)
waiting, seen, missing = list(names), set(), set()
while waiting:
    name = waiting.pop()
    if name in seen:
        continue
    seen.add(name)
    file = os.path.join(folder, name)
    if not os.path.isfile(file):
        missing.add(name)
    elif name.endswith((".slangp", ".slang", ".inc", ".h", ".glsl")):
        waiting += uses(name, file)
# (the license and notice of a preset that has its own go with it)
for name in names:
    for paper in ("LICENSE", "NOTICE"):
        paper = os.path.join(os.path.dirname(name), paper)
        if os.path.isfile(os.path.join("naomi/shaders", paper)) and not os.path.isfile(os.path.join(folder, paper)):
            missing.add(paper)
print("\n".join(sorted(missing)))
PY
)
if [ -n "$missing" ]; then
    echo "error: $folder lacks presets the Shader choice names, or files they use (made before they were added? remove it and run" \
         "naomi/tools/librashader.sh again):" >&2
    echo "$missing" | sed 's/^/  /' >&2
    exit 1
fi
