#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Every feature's settings page, in every game, the runtime and the port, must be named in port/netplay.cpp's NetPage: online
# play decides by the page whether a feature is the host's, each player's own or off, and one on a page nobody named would be
# turned off without a word (free play was, in four games). Reads the sources: no game's files, nothing built.
import pathlib
import re
import sys

root = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else pathlib.Path(__file__).resolve().parent.parent
files = [f for d in ("runtime", "port", "games") for f in sorted((root / d).rglob("*")) if f.suffix in (".cpp", ".h")]
text = {f: re.sub(r"^\s*//.*$", "", f.read_text(errors="replace"), flags=re.M) for f in files}

# The pages' names given as constants: by the constant's name and the namespace-qualified ones used for them
constants = {}
for f in files:
    space = {"session.h": "session::", "model.h": "model::"}.get(f.name, "")
    for name, value in re.findall(r'\b(k\w*Page) = "([^"]*)"', text[f]):
        if f.parent.name == "runtime" and f.name in ("session.h", "model.h", "game.h"):
            constants[space + name] = value


def page(word, f=None):
    if word.startswith('"'):
        return word[1:-1]
    if f is not None and f.name == "model.cpp" and f.parent.name == "runtime":
        word = "model::" + word # (its own names for them, inside its namespace)
    return constants.get(word)


body = re.search(r"NetPage\(const std::string &category\) \{(.*?)\n\}", text[root / "port/netplay.cpp"], re.S).group(1)
named = {page(w) for w in re.findall(r"\{(\"[^\"]+\"|[\w:]+), NetShare::\w+\}", body)}
if not named or None in named:
    sys.exit("check_net_pages: NetPage's table could not be read")

# A feature: {name, page, "label", ...} with a name in small letters (or a name constant of the session's). A page given as a
# variable is one of a helper's arguments: counted, and its callers' word is not seen here (the runner checks the real list)
entry = re.compile(r'\{\s*("[a-z0-9_]+"|session::k\w+|kStage|kStartOverAt)\s*,\s*("[A-Z][^"]*"|(?:\w+::)*k\w*Page|page)\s*,\s*"[^"]*"\s*,\s*"')
bad, count, helpers, games = [], 0, 0, set()
for f in files:
    for m in entry.finditer(text[f]):
        name, word = m.groups()
        if word == "page":
            helpers += 1
            continue
        count += 1
        if "games" in f.parts:
            games.add(f.relative_to(root).parts[1])
        if page(word, f) not in named:
            bad.append(f"{f.relative_to(root)}: {name} is on the page {word}, which NetPage does not name")
for b in bad:
    print(b)
if bad:
    sys.exit(f"check_net_pages: {len(bad)} of {count} features: say in port/netplay.cpp's NetPage what their page is online")
print(f"check_net_pages: {count} features, {len(games)} games' own among them, all on pages online play knows "
      f"({helpers} more whose page a helper is given: the runner checks each game's real list as it starts)")
