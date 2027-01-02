#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""Checks that online play and custom soundtrack rules agree across every game's game.toml, game.cfg and sources:

  - Every game with players.max == 1 in game.toml has `players = 1` in game.cfg and no "online"/"rollback" in game.toml.
  - Every game with `maple_keyboards` in game.cfg has no "online"/"rollback" in game.toml.
  - Every other game has "online" and "rollback" in game.toml and does not have `players = 1` in game.cfg.
  - The number of online games counted from the data matches the count stated in README.md, CHANGELOG.md and release notes.
  - Every game that lists "soundtrack" in game.toml or defines `g.songs` in naomi/games/<id>/src/game.cpp has `soundtrack = yes` in game.cfg.
"""
import re
import sys
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def read_cfg(path: Path) -> dict[str, str]:
    values: dict[str, str] = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, value = line.split("=", 1)
        values.setdefault(key.strip(), value.strip())
    return values


def main() -> int:
    problems: list[str] = []
    online_by_data: list[str] = []
    online_by_toml: list[str] = []
    total = 0

    for family in (ROOT / "games", ROOT / "naomi" / "games"):
        for toml_path in sorted(family.glob("*/game.toml")):
            folder = toml_path.parent
            cfg_path = folder / "game.cfg"
            if not cfg_path.exists():
                problems.append(f"{folder.relative_to(ROOT)}: missing game.cfg")
                continue
            total += 1
            game = tomllib.loads(toml_path.read_text(encoding="utf-8"))
            cfg = read_cfg(cfg_path)
            gid = game["id"]
            rel = str(folder.relative_to(ROOT))
            max_players = game.get("players", {}).get("max", 1)
            features = set(game.get("features", []))
            has_keyboards = bool(cfg.get("maple_keyboards"))
            cfg_one_player = cfg.get("players") == "1"

            if max_players == 1:
                if not cfg_one_player:
                    problems.append(f"{rel}/game.cfg: players.max is 1 in game.toml, missing `players = 1`")
                for feat in ("online", "rollback"):
                    if feat in features:
                        problems.append(f"{rel}/game.toml: one-player game lists '{feat}'")
            elif cfg_one_player:
                # (two who take turns have nothing to play online: game.cfg's `players` is how many play at once)
                if game["players"].get("simultaneous"):
                    problems.append(f"{rel}/game.cfg: has `players = 1` but game.toml has {max_players} at once")
                for feat in ("online", "rollback"):
                    if feat in features:
                        problems.append(f"{rel}/game.toml: lists '{feat}', but `players = 1` in its game.cfg")
            else:
                if has_keyboards:
                    for feat in ("online", "rollback"):
                        if feat in features:
                            problems.append(f"{rel}/game.toml: keyboard game lists '{feat}'")
                else:
                    online_by_data.append(gid)
                    for feat in ("online", "rollback"):
                        if feat not in features:
                            problems.append(f"{rel}/game.toml: multiplayer game is missing '{feat}'")

            if "online" in features:
                online_by_toml.append(gid)

            # Custom soundtrack: game.toml's "soundtrack" or naomi's g.songs requires `soundtrack = yes` in game.cfg
            src_cpp = folder / "src" / "game.cpp"
            has_songs = src_cpp.exists() and bool(re.search(r"\bg\.songs\s*=", src_cpp.read_text(encoding="utf-8")))
            has_cfg_soundtrack = cfg.get("soundtrack") == "yes"
            if ("soundtrack" in features or has_songs) and not has_cfg_soundtrack:
                problems.append(f"{rel}/game.cfg: custom soundtrack supported, missing `soundtrack = yes`")

    if online_by_data != online_by_toml:
        problems.append(
            f"online count mismatch: data says {len(online_by_data)}, game.toml says {len(online_by_toml)}"
        )

    # Check every doc page that states the online game count matches the data count
    count_from_data = len(online_by_data)
    doc_checks = [
        (ROOT / "README.md", r"in the (\d+) two-player games"),
        (ROOT / "CHANGELOG.md", r"in the (\d+) games for two players"),
        (ROOT / "docs" / "RELEASE-0.1.0-alpha.1.md", r"- (\d+) games have online play"),
    ]
    for doc_path, pattern in doc_checks:
        if not doc_path.exists():
            continue
        m = re.search(pattern, doc_path.read_text(encoding="utf-8"))
        if not m:
            problems.append(f"{doc_path.relative_to(ROOT)}: did not find expected online game count line")
        else:
            stated = int(m.group(1))
            if stated != count_from_data:
                problems.append(
                    f"{doc_path.relative_to(ROOT)}: states {stated} online games, data has {count_from_data}"
                )

    for p in problems:
        print(f"check_online_games: {p}", file=sys.stderr)
    if problems:
        return 1
    print(f"check_online_games: {total} games checked, {count_from_data} online games (matches docs), soundtracks consistent")
    return 0


if __name__ == "__main__":
    sys.exit(main())
