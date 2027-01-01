#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""Compiled files that ninja saved with no record of what they were made from (a compile cut short): it never makes them again
when a header changes, and the program crashes. (Rival Schools did, 2026-12-31: the CPU's record had grown, one of its files
had not heard.) They are removed, so the next build makes them again.

    tools/check_records.py BUILD...     (ends with 1 if there was one)
"""
import os
import struct
import sys


def without(path):
    with open(path, "rb") as f:
        data = f.read()
    at = data.index(b"\n") + 1
    if struct.unpack_from("<i", data, at)[0] != 4:
        sys.exit(f"check_records: {path}: a version of ninja's records this does not know")
    at += 4
    names, count = [], {}
    while at + 4 <= len(data):
        size, = struct.unpack_from("<I", data, at)
        record = data[at + 4:at + 4 + (size & 0x7FFFFFFF)]
        if len(record) < size & 0x7FFFFFFF:
            break  # (cut short: ninja drops it too)
        at += 4 + len(record)
        if size >> 31:
            count[struct.unpack_from("<I", record)[0]] = (len(record) - 12) // 4
        else:
            names.append(record[:-4].rstrip(b"\0").decode())
    return [names[n] for n, sources in count.items() if not sources]


def main():
    found = 0
    for build in sys.argv[1:]:
        records = os.path.join(build, ".ninja_deps")
        for name in without(records) if os.path.exists(records) else []:
            file = os.path.join(build, name)
            if name.endswith(".o") and os.path.exists(file):
                os.remove(file)
                found += 1
                print(f"check_records: {file} had no record of its sources: removed, build again")
    if found:
        sys.exit(1)
    print("check_records: every compiled file knows its sources")


if __name__ == "__main__":
    main()
