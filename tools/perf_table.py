#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""A game's log (logs/game.log, frontend/perf_log.h) as a table: a row for each set of options, in the order first played.

    tools/perf_table.py game.log [...]
    ssh DEVICE cat .../logs/game.log | tools/perf_table.py -

What every set has in common is said once, above; a row says what differs. The median and p95 are the summaries' own, at the mean by
their frames (a median of all the frames is not in the log); "most" is the longest frame, "late" the frames over the board's
frame a minute of play. A set played for under 10 seconds is marked "short"."""
import re
import sys

LINE = re.compile(
    r"host: (\d+) frames in \d+ s: the port's time a frame ([\d.]+) ms median, ([\d.]+) p95, ([\d.]+) most \(the board's frame: ([\d.]+) ms; (\d+) over it, (\d+) a minute\); "
    r"at the mean ([\d.]+): board ([\d.]+), larger picture ([\d.]+), frames ahead ([\d.]+), sooner picture ([\d.]+), lag readout ([\d.]+)(?:, rewind ([\d.]+))?, rest ([\d.]+);")
PARTS = ("board", "larger", "ahead", "sooner", "readout", "rewind", "rest")


def sets(lines):
    """{options line: [frames, frame ms, late, most, sums of median, p95, mean and the parts]}"""
    rows, now = {}, "(before the first options line)"
    for line in lines:
        if line.startswith("options: "):
            now = line[9:].strip()
        elif found := LINE.match(line):
            n, late = int(found[1]), int(found[6])
            row = rows.setdefault(now, [0, float(found[5]), 0, 0.0, [0.0] * 10])
            row[0] += n
            row[2] += late
            row[3] = max(row[3], float(found[4]))
            for i, value in enumerate([found[2], found[3], *(found[k] for k in range(8, 16))]):
                row[4][i] += n * float(value or 0)
    return rows


def table(rows):
    chosen = [dict(part.split("=", 1) for part in options.split("; ") if "=" in part) for options in rows]
    names = list(dict.fromkeys(name for one in chosen for name in one))
    same = [name for name in names if len({one.get(name) for one in chosen}) == 1]
    out = ["The same in all: " + "; ".join(f"{name}={chosen[0][name]}" for name in same), ""] if same else []
    head = ["options", "seconds", "median", "p95", "most", "late a minute", *PARTS]
    out += ["| " + " | ".join(head) + " |", "| " + " | ".join(["---"] + ["---:"] * (len(head) - 1)) + " |"]
    for options, one, (n, frame, late, most, sums) in zip(rows, chosen, rows.values()):
        seconds = n * frame / 1000
        words = "; ".join(f"{name}={one.get(name, '-')}" for name in names if name not in same) or ("all" if one else options)
        cells = [words + (" (short)" if seconds < 10 else ""), f"{seconds:.0f}", f"{sums[0] / n:.1f}", f"{sums[1] / n:.1f}", f"{most:.1f}", f"{late * 60 / seconds:.0f}"]
        out.append("| " + " | ".join(cells + [f"{value / n:.1f}" for value in sums[3:]]) + " |")
    return "\n".join(out)


def main():
    if len(sys.argv) < 2 or sys.argv[1] in ("-h", "--help"):
        sys.exit(__doc__)
    for path in sys.argv[1:]:
        with (sys.stdin if path == "-" else open(path, encoding="utf-8", errors="replace")) as file:
            rows = sets(file)
        if len(sys.argv) > 2:
            print(f"\n{path}\n")
        print(table(rows) if rows else "no summary with its options in this log (a build from before them, or under a second of play)")


if __name__ == "__main__":
    main()
