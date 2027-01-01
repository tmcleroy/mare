#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""Checks that every menu row and Tr() string has a translation in Spanish, Korean and Brazilian Portuguese,
with matching {} placeholders and no duplicate keys. Run by `make check`."""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
C_STR = r'"(?:[^"\\]|\\.)*"'
C_SEQ = rf"(?:{C_STR}(?:\s*{C_STR})*)"
PAIR_RE = re.compile(rf'\{{\s*({C_SEQ})\s*,\s*({C_SEQ})\s*\}}')


def unescape(s: str) -> str:
    out = []
    i = 0
    while i < len(s):
        if s[i] == "\\" and i + 1 < len(s):
            nxt = s[i + 1]
            if nxt == "u" and i + 5 < len(s):
                out.append(chr(int(s[i + 2 : i + 6], 16)))
                i += 6
                continue
            out.append({"n": "\n", "t": "\t", "r": "\r", '"': '"', "\\": "\\"}.get(nxt, "\\" + nxt))
            i += 2
        else:
            out.append(s[i])
            i += 1
    return "".join(out)


def join_c_seq(seq: str) -> str:
    return "".join(unescape(p[1:-1]) for p in re.findall(C_STR, seq))


def parse_table(path: pathlib.Path, array_name: str) -> tuple[dict[str, str], list[str]]:
    text = path.read_text(encoding="utf-8")
    m = re.search(rf"\b{re.escape(array_name)}\s*\[\s*\]\s*=\s*\{{", text)
    if not m:
        sys.exit(f"check_i18n: array {array_name} not found in {path.relative_to(ROOT)}")
    end = text.find("\n};", m.end())
    body = text[m.end() : end if end != -1 else len(text)]
    table, dups = {}, []
    for mm in PAIR_RE.finditer(body):
        k = join_c_seq(mm.group(1))
        v = join_c_seq(mm.group(2))
        if k in table:
            dups.append(k)
        table[k] = v
    return table, dups


def format_placeholders(s: str) -> list[str]:
    return re.findall(r"\{[0-9]*\}", s)


def extract_menu_rows() -> set[str]:
    """Extract menu row titles, page names, and Tr()/TrFormat() literals from source files."""
    needed: set[str] = set()

    # 1. Tr("...") and TrFormat("...") literals across frontend/, launcher/src/, naomi/port/, naomi/runtime/, runtime/
    tr_re = re.compile(rf"\b(?:Tr|TrFormat)\s*\(\s*({C_SEQ})")
    for base in ("frontend", "launcher/src", "naomi/port", "naomi/runtime", "runtime"):
        for p in sorted((ROOT / base).rglob("*")):
            if p.suffix not in (".h", ".cpp", ".inc") or p.name.startswith("i18n_"):
                continue
            text = p.read_text(encoding="utf-8", errors="ignore")
            for m in tr_re.finditer(text):
                s = join_c_seq(m.group(1))
                if re.search(r"[A-Za-z]", s):
                    needed.add(s)

    # 2. FeatureInfo rows: {"id", "Category", "Title", ...} in runtime/, games/, naomi/runtime/, naomi/games/
    # Match struct initializer {"snake_id", "Category", "Title", ...}
    feat_re = re.compile(
        rf'\{{\s*"([a-z0-9_]+)"\s*,\s*({C_SEQ})\s*,\s*({C_SEQ})\s*,'
    )
    feature_files = [
        ROOT / "runtime/features.cpp",
        ROOT / "runtime/shmup.cpp",
        ROOT / "runtime/practice.cpp",
        ROOT / "runtime/dodge.cpp",
        ROOT / "runtime/dodge_custom.cpp",
        ROOT / "naomi/runtime/features.cpp",
        ROOT / "naomi/runtime/dummy.h",
        ROOT / "naomi/runtime/model_panel.h",
        *sorted((ROOT / "runtime/fight").glob("*.h")),
        *sorted((ROOT / "games").glob("*/src/*.cpp")),
        *sorted((ROOT / "naomi/games").glob("*/src/*.cpp")),
    ]
    known_pages = {
        "Advanced", "Arcade", "Arcade monitor", "Board", "Cheats", "Controls", "Display", "Dummy",
        "Gadgets", "Game", "Hit boxes", "Input latency", "Online", "Recording viewer",
        "Recordings", "Scene export", "Shaders", "Side art", "Sound", "Training mode", "Video",
    }
    for p in feature_files:
        if not p.exists():
            continue
        text = p.read_text(encoding="utf-8", errors="ignore")
        for m in feat_re.finditer(text):
            cat = join_c_seq(m.group(2))
            title = join_c_seq(m.group(3))
            if cat in known_pages:
                needed.add(cat)
                if re.search(r"[A-Za-z]", title):
                    needed.add(title)

    # 3. Autofire buttons from games/*/game.cfg -> "Autofire: <button>" (composed via port::ComposeFeatures)
    for cfg in sorted((ROOT / "games").glob("*/game.cfg")):
        for line in cfg.read_text(encoding="utf-8", errors="ignore").splitlines():
            if line.startswith("buttons ="):
                for btn in line.split("=", 1)[1].split("|"):
                    btn = btn.strip()
                    if btn and re.search(r"[A-Za-z]", btn):
                        needed.add(f"Autofire: {btn}")

    # 4. Common gadgets from frontend/gadget_rows.h
    needed.update({"Gadgets", "Speed graph", "FPS graph", "Controls"})
    # 5. A recording's words (naomi/port/replay_head.h, match_replay.cpp; the viewer's notice)
    head = (ROOT / "naomi/port/replay_head.h").read_text(encoding="utf-8")
    needed.update(join_c_seq(m.group(1)) for m in re.finditer(rf'[?:n]\s+("Made by {C_STR[1:]})', head))
    needed.update({"Of another game.", "PLAYS DIFFERENTLY THAN RECORDED"})
    return needed


def extract_menu_help() -> set[str]:
    """The help under a menu row (a feature's, a page's, a command's), a feature's values, and the names of pages and commands: the menu asks
    for them by themselves (recomp-common/menu.cpp), so no Tr() stands beside them in the source."""
    # {"id", kPage, "Title", "Help"  and  {kPage, "Title", "Help"  and  {"Page", kParent, "Help"
    value = rf"(?:{C_SEQ}|[A-Za-z_][\w:]*)"
    text_of = rf"(?:std::string\s*\(\s*)?({C_SEQ})"
    feature = re.compile(rf'\{{\s*"[a-z0-9_]+"\s*,\s*{value}\s*,\s*{value}\s*,\s*{text_of}')
    row = re.compile(rf"\{{\s*({value})\s*,\s*({value})\s*,\s*{text_of}\s*[,}}+)]")
    either = re.compile(rf"\?\s*({C_SEQ})\s*:\s*({C_SEQ})")
    # constexpr const char *kPage = "Name"  and a feature's values: {"id", kPage, "Title", "Help", 0, {"Off", "On"}
    page = re.compile(rf"\*\s*(?:const\s+)?k\w*Page(?:Name)?\s*=\s*({C_SEQ})")
    values = re.compile(rf'\{{\s*"[a-z0-9_]+"\s*,\s*{value}\s*,\s*{value}\s*,\s*{C_SEQ}\s*,\s*[^{{}}"]*\{{((?:\s*{C_SEQ}\s*,?)+)\}}')
    needed: set[str] = set()
    for base in ("frontend", "runtime", "games", "naomi/port", "naomi/runtime", "naomi/games"):
        for p in sorted((ROOT / base).rglob("*")):
            if p.suffix not in (".h", ".cpp", ".inc") or p.name.startswith("i18n_") or p.name == "backup_start.h":
                continue
            text = p.read_text(encoding="utf-8", errors="ignore")
            for m in feature.finditer(text):
                needed.add(join_c_seq(m.group(1)))
            for m in row.finditer(text):
                words = join_c_seq(m.group(3))
                if not re.search(r"[a-z] .*[a-z][.!?]", words):
                    continue  # (a list of short words: a feature's values, a game's own names)
                needed.add(words)
                for name in m.group(1, 2):
                    if name.startswith('"') and not re.fullmatch(r'"[a-z0-9_]*"', name):
                        needed.add(join_c_seq(name))
            for m in page.finditer(text):
                needed.add(join_c_seq(m.group(1)))
            for m in values.finditer(text):
                needed.update(v for v in (join_c_seq(x) for x in re.findall(C_STR, m.group(1))) if re.search(r"[A-Za-z]{2}", v))
            # (a help chosen between two: "..." : "...", whole sentences)
            for m in either.finditer(text):
                for words in map(join_c_seq, m.groups()):
                    if re.match(r"[A-Z].* .*\.$", words) and len(words) > 60:
                        needed.add(words)
    # (not a feature's id; nor the start of a help a game's own words end, which has no words to end it in any game now)
    return {s for s in needed if re.search(r"[A-Za-z]", s) and not re.fullmatch(r"[a-z0-9_-]+", s) and not s.endswith(": ")}


def extract_notices() -> set[str]:
    """What a game says over its picture and in the menu's note line: say(), SetNotice(), SetStatus(), menu.Note() and
    netScreen.Told() translate what they are given, so their texts have no Tr() of their own; nor have the words
    scene.cpp and controls.h hand back to be said, and the names on the menu's bar (MenuRow::Action)."""
    said = re.compile(r"(?<![\w.])(?:say|SetNotice|SetStatus|menu\.Note|netScreen\.Told)\(")
    back = re.compile(rf"(?:\breturn|\bm_said\s*=|\bsaid\s*=)\s*({C_SEQ})\s*;")
    bar = re.compile(rf"MenuRow::Action\s*,\s*\w+\s*,\s*({C_SEQ})")
    not_words = {"screenshots/", ".png", " clip"}  # (a file's name put into a notice)
    needed: set[str] = set()
    for base in ("frontend", "naomi/port", "naomi/runtime"):
        for p in sorted((ROOT / base).rglob("*")):
            if p.suffix not in (".h", ".cpp") or p.name.startswith("i18n_"):
                continue
            text = p.read_text(encoding="utf-8", errors="ignore")
            for m in said.finditer(text):
                # (the call's words, up to its closing bracket)
                at, depth = m.end(), 1
                while depth and at < len(text):
                    if text[at] == '"':
                        at = re.compile(C_STR).match(text, at).end()
                        continue
                    depth += {"(": 1, ")": -1}.get(text[at], 0)
                    at += 1
                needed.update(join_c_seq(x.group(0)) for x in re.finditer(C_SEQ, text[m.end() : at]))
            needed.update(join_c_seq(m.group(1)) for m in bar.finditer(text))
            if p.name in ("scene.cpp", "controls.h"):
                needed.update(w for w in (join_c_seq(m.group(1)) for m in back.finditer(text)) if " " in w)
    return {s for s in needed - not_words if re.search(r"[A-Za-z]{3}", s)}


def composed_keys(table: dict[str, str]) -> set[str]:
    """Return keys synthesized at runtime by port::detail::ComposeFeatures() in frontend/i18n.h."""
    out: set[str] = set()
    i18n_h = (ROOT / "frontend/i18n.h").read_text(encoding="utf-8")
    m = re.search(r"for \(const char \*button : \{([^}]+)\}\)", i18n_h)
    if m and "Autofire: {}" in table:
        for b in re.findall(C_STR, m.group(1)):
            btn = unescape(b[1:-1])
            if btn in table:
                out.add(f"Autofire: {btn}")
    return out


def main() -> int:
    langs = [
        ("es", "recomp-common/i18n_es.h", "kSpanish", "frontend/i18n_es.h", "kSpanish", "kSpanishWords"),
        ("pt-BR", "recomp-common/i18n_pt_br.h", "kPortuguese", "frontend/i18n_pt_br.h", "kPortuguese", "kPortugueseWords"),
        ("ko", "recomp-common/i18n_ko.h", "kKorean", "frontend/i18n_ko.h", "kKorean", "kKoreanWords"),
    ]
    needed = extract_menu_rows() | extract_menu_help() | extract_notices()
    failures: list[str] = []

    for code, rc_path, rc_arr, fe_path, fe_arr, bk_arr in langs:
        rc_tbl, _ = parse_table(ROOT / rc_path, rc_arr)
        fe_tbl, fe_dups = parse_table(ROOT / fe_path, fe_arr)
        bk_tbl, bk_dups = parse_table(ROOT / "frontend/backup_start.h", bk_arr)

        for d in fe_dups:
            failures.append(f"[{code}] duplicate key in {fe_path}: {d!r}")
        for d in bk_dups:
            failures.append(f"[{code}] duplicate key in frontend/backup_start.h: {d!r}")

        # Validate placeholders & non-empty values in MARE-owned tables
        for src_name, tbl in ((fe_path, fe_tbl), ("frontend/backup_start.h", bk_tbl)):
            for k, v in tbl.items():
                if not v.strip():
                    failures.append(f"[{code}] empty translation in {src_name}: {k!r}")
                pk, pv = format_placeholders(k), format_placeholders(v)
                if len(pk) != len(pv):
                    failures.append(f"[{code}] placeholder mismatch in {src_name}: {k!r} ({pk}) -> {v!r} ({pv})")

        have = set(rc_tbl) | set(fe_tbl) | set(bk_tbl) | composed_keys(fe_tbl)
        # (a gadget's help is looked up with the words every gadget's ends with: gadget_rows.h's kGadgetAbout)
        missing = sorted(s for s in needed if s not in have and s + " Needs a wide window." not in have)
        for s in missing:
            failures.append(f"[{code}] missing translation: {s!r}")

    if failures:
        for line in failures[:400]:
            print(f"i18n FAIL: {line}", file=sys.stderr)
        if len(failures) > 400:
            print(f"... and {len(failures) - 400} more", file=sys.stderr)
        return 1

    print(f"i18n: {len(needed)} menu rows and UI strings checked across es, pt-BR, ko — all present")
    return 0


if __name__ == "__main__":
    sys.exit(main())
