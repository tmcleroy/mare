# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""Check deployment targets in the actual link inputs, including archive members."""
import pathlib
import plistlib
import re
import shlex
import subprocess
import sys


def version(value):
    parts = tuple(map(int, value.split(".")))
    return parts + (0,) * (3 - len(parts))


def inputs(build, targets):
    commands = subprocess.check_output(["ninja", "-t", "commands", *targets], cwd=build, text=True)
    files = set()
    for command in commands.splitlines():
        if " -c " in command:
            continue
        words = shlex.split(command)
        for word in words:
            if word.startswith("@") and word.endswith(".rsp"):
                raise ValueError(f"cannot inspect response file {word}")
            if word.endswith((".a", ".o", ".dylib")) and not word.startswith("-"):
                files.add(word)
    if not files:
        raise ValueError(f"{build} links nothing")
    return sorted(files)


def inspect(build, files, needs):
    failed = False
    for i in range(0, len(files), 64):
        batch = files[i:i+64]
        for name in batch:
            if not (build / name).is_file():
                raise ValueError(f"missing link input {name}")
        # Stream the load commands. A large translated program has thousands.
        with subprocess.Popen(["otool", "-l", *batch], cwd=build, stdout=subprocess.PIPE, text=True) as tool:
            seen = set()
            records = {}
            old = False
            for line in tool.stdout:
                if line.startswith("Archive : "):
                    continue
                if line.endswith(":\n") and not line[0].isspace():
                    member = line[:-2]
                    file = re.sub(r"\([^()]*\)$", "", member)
                    seen.add(file)
                    records[member] = None
                    old = False
                fields = line.split()
                if len(fields) < 2:
                    continue
                if fields[0] == "cmd":
                    old = fields[1] == "LC_VERSION_MIN_MACOSX"
                elif fields[0] == "minos" or (old and fields[0] == "version"):
                    records[member] = fields[1]
            if tool.wait():
                raise ValueError("otool failed")
        missing = set(batch) - seen
        if missing:
            raise ValueError("no load commands for " + ", ".join(sorted(missing)))
        for member, minimum in records.items():
            if not minimum or version(minimum) > version(needs):
                print(f"error: {member} (macOS {minimum or 'unknown'}, need {needs} or older)", file=sys.stderr)
                failed = True
    if failed:
        sys.exit(1)
    print(f"{build}: all {len(files)} inputs checked for macOS {needs}")


if __name__ == "__main__":
    try:
        folder = pathlib.Path(sys.argv[1])
        target = plistlib.loads(pathlib.Path(__file__).with_name("Info.plist").read_bytes())["LSMinimumSystemVersion"]
        inspect(folder, inputs(folder, sys.argv[2:]), target)
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        sys.exit(f"error: {error}")
