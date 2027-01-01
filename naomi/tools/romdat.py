#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from cps2recomp.
#
# Writes dat/naomicomp.dat: a ROM manager's list (Logiqx XML, as clrmamepro and ROMVault read it) of every ROM set the
# games play and of each file in it the port reads, with its size, CRC32 and SHA-1; a GD-ROM game's disc is a <disk>
# with its SHA-1, as MAME lists it. games/*/game.cfg gives the sets and their files' names and CRCs (rom, rom_interleave,
# pic, board_id; gdrom and gdrom_sha1), runtime/romset.cpp the BIOS files the port reads from the BIOS sets (naomi, awbios). The
# sizes and SHA-1s come from the list as it is (a file it has already), else from MAME's own list (`mame -listxml`), else
# from the files themselves in a folder of ROM sets. A clone names its parent (cloneof, romof), and a file it shares with
# the parent names the parent's file (merge), as MAME's list does, so split, merged and non-merged sets all check.
#   tools/romdat.py [--roms FOLDER]             write dat/naomicomp.dat (FOLDER: where the sets are, ../naomi-roms)
#   tools/romdat.py --out PATH [--version VER]  write the dat for VER (default: VERSION) to PATH, needing no MAME or ROMs
#   tools/romdat.py --check                     only say whether it is as the games list their sets, needing no MAME and no set (CI)
import glob
import hashlib
import os
import re
import subprocess
import sys
import xml.etree.ElementTree as ET
import zipfile
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
os.chdir(ROOT)

OUT = os.path.join(ROOT, "dat", "naomicomp.dat")
HOME = "https://github.com/tmcleroy/mare"


def read_cfg(path):
    cfg = {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line and not line.startswith("#") and "=" in line:
                key, _, value = line.partition("=")
                cfg[key.strip()] = value.strip()
    return cfg


def files(text):
    """game.cfg's "name:crc@offset name:crc ..." as (name, crc) pairs"""
    out = []
    for word in text.split():
        name, _, crc = word.partition(":")
        out.append((name, crc.split("@")[0].lower().zfill(8)))
    return out


def bios_sets():
    """The BIOS sets the port reads (runtime/romset.cpp): name -> CRCs of the files it looks for, by CRC, in them. The
    NAOMI BIOS, the MIE's firmware, the main board's EEPROM image and the cartridge board's serial flash image from naomi
    (the BIOS is used only for the BIOS's own boot, a check: the port boots in C++, and a set without it plays); the
    Atomiswave BIOS from awbios."""
    with open(os.path.join(ROOT, "runtime", "romset.cpp"), encoding="utf-8") as f:
        source = f.read()
    block = re.search(r"kBioses\[\] = \{(.*?)\};", source, re.S)
    mie = re.search(r"kMieFirmware = 0x([0-9a-f]{8})", source)
    if not block or not mie:
        sys.exit("romdat.py: runtime/romset.cpp no longer lists kBioses and kMieFirmware as this reads them")
    naomi = re.findall(r"0x([0-9a-f]{8})", block.group(1)) + [mie.group(1)]
    # (the others are in the loader's code as literals: found there, or this must change with it)
    for crc in ("fea29cbb", "3ea24b6a", "d3e80a9f", "719b2b0b"):
        if "0x" + crc not in source:
            sys.exit("romdat.py: runtime/romset.cpp no longer reads 0x%s" % crc)
    return {"naomi": naomi + ["fea29cbb", "3ea24b6a"], "awbios": ["d3e80a9f", "719b2b0b"]}


def sets():
    """Every set the games play: name -> {description, parent, files: [(name, crc)], disks: [(name, sha1)], bios}"""
    found = {}
    for path in sorted(glob.glob(os.path.join(ROOT, "games", "*", "game.cfg"))):
        cfg = read_cfg(path)
        listed = files(" ".join(cfg.get(key, "") for key in ("rom", "rom_interleave")) + " " + cfg.get("pic", "") + " " + cfg.get("board_id", ""))
        one = {"description": cfg.get("rom_name", cfg.get("name", "")), "parent": cfg.get("version_of", ""),
               "files": [], "disks": [], "bios": ""}
        for name, crc in listed:
            same = [f for f in one["files"] if f[0] == name]
            if same and same[0][1] != crc:
                sys.exit("romdat.py: set %s has two files %s, CRCs %s and %s" % (cfg["rom_set"], name, same[0][1], crc))
            if not same:
                one["files"].append((name, crc))
        if cfg.get("gdrom"):
            one["disks"].append((os.path.splitext(os.path.basename(cfg["gdrom"]))[0], cfg.get("gdrom_sha1", "")))
        if cfg["rom_set"] in found:
            sys.exit("romdat.py: two games have the set %s" % cfg["rom_set"])
        found[cfg["rom_set"]] = one
    return found


def mame(names):
    """MAME's list of these sets: name -> {cloneof, description, year, manufacturer, roms: [attrs], disks: [attrs]}"""
    out = {}
    try:
        # (only the names MAME has: it stops at one it does not)
        have = {line.split()[0] for line in subprocess.run(["mame", "-listfull"], capture_output=True, text=True).stdout.splitlines()[1:]
                if line.strip()}
        names = sorted(name for name in names if name in have)
        text = subprocess.run(["mame", "-listxml"] + names, capture_output=True, text=True).stdout if names else ""
    except OSError:
        return out
    if "<machine" not in text:
        return out
    for machine in ET.fromstring(text).iter("machine"):
        if machine.get("isdevice") == "yes" and machine.get("name") != "mie":
            continue
        out[machine.get("name")] = {
            "cloneof": machine.get("cloneof", ""),
            "romof": machine.get("romof", ""),
            "description": machine.findtext("description", ""),
            "year": machine.findtext("year", ""),
            "manufacturer": machine.findtext("manufacturer", ""),
            "roms": [dict(rom.attrib) for rom in machine.iter("rom") if rom.get("crc")],
            "disks": [dict(disk.attrib) for disk in machine.iter("disk")],
        }
    return out


def scan(folder, wanted):
    """The size and SHA-1 of each file with a CRC wanted, from the zips of ROM sets under the folder"""
    out = {}
    for top, dirs, names in os.walk(folder):
        dirs[:] = [d for d in dirs if not d.startswith(".")]
        for name in names:
            if name.endswith(".zip"):
                try:
                    with zipfile.ZipFile(os.path.join(top, name)) as z:
                        for info in z.infolist():
                            crc = "%08x" % info.CRC
                            if crc in wanted and crc not in out:
                                data = z.read(info)
                                if zlib.crc32(data) == info.CRC:
                                    out[crc] = (str(len(data)), hashlib.sha1(data).hexdigest())
                except (zipfile.BadZipFile, OSError):
                    pass
    return out


def known():
    """The list as it is, as mame() gives MAME's: what a set has already, for the sets MAME is not asked of"""
    out = {}
    if os.path.exists(OUT):
        for game in ET.parse(OUT).getroot().iter("game"):
            out[game.get("name")] = {
                "cloneof": game.get("cloneof", ""),
                "romof": game.get("romof", ""),
                "description": game.findtext("description", ""),
                "year": game.findtext("year", ""),
                "manufacturer": game.findtext("manufacturer", ""),
                "roms": [dict(rom.attrib) for rom in game.iter("rom")],
                "disks": [dict(disk.attrib) for disk in game.iter("disk")],
            }
    return out


def esc(text):
    return text.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace('"', "&quot;")


def default_version():
    with open(os.path.join(ROOT, "VERSION"), encoding="utf-8") as f:
        return f.read().strip()


def build(check, roms, version):
    found = sets()
    bios = bios_sets()
    for name in bios:
        found[name] = {"description": "", "parent": "", "files": [], "disks": [], "bios": "yes", "crcs": bios[name]}
    # (the MIE's firmware is the MIE device's file in MAME's list, and in the NAOMI BIOS set's zip, where the port looks for it)
    listed = {} if check else mame(set(found) | {"mie"})
    device = listed.pop("mie", None)
    if device and "naomi" in listed:
        listed["naomi"]["roms"] += device["roms"]
    # (the parents MAME names that no game here plays)
    more = {m["cloneof"] for m in listed.values() if m["cloneof"] and m["cloneof"] not in listed}
    if more:
        listed.update(mame(more))
    # (the sets MAME did not give, as the list has them from before)
    for name, machine in known().items():
        listed.setdefault(name, machine)
    hashes = {}
    # (the parents the list names that the games do not play: their files that the clones share, as MAME has them)
    parents = {}
    for name, one in found.items():
        parent = listed.get(name, {}).get("cloneof") or one["parent"]
        if parent == name:
            parent = ""
        one["parent"] = parent
        if parent and parent not in found:
            parents.setdefault(parent, [])
    for name, one in found.items():
        for attrs in listed.get(name, {}).get("roms", []):
            hashes.setdefault(attrs["crc"], (attrs.get("size"), attrs.get("sha1")))
    for parent in parents:
        machine = listed.get(parent)
        if not machine:
            sys.exit("romdat.py: %s, a parent set, is not in MAME's list or the list as it is: run with MAME" % parent)
        shared = {crc for name, one in found.items() if one["parent"] == parent for _, crc in one["files"]}
        found[parent] = {"description": machine["description"], "parent": "", "bios": "",
                         "files": [(attrs["name"], attrs["crc"]) for attrs in machine["roms"] if attrs["crc"] in shared],
                         "disks": []}
        for attrs in machine["roms"]:
            hashes.setdefault(attrs["crc"], (attrs.get("size"), attrs.get("sha1")))
    # (a BIOS set's files: those of the CRCs the port looks for, named as MAME names them)
    for name, one in found.items():
        if one["bios"]:
            ours = listed.get(name, {}).get("roms", [])
            have = {a["crc"] for a in ours}
            for crc in one["crcs"]:
                if crc in have:
                    one["files"].extend((a["name"], a["crc"]) for a in ours if a["crc"] == crc and (a["name"], a["crc"]) not in one["files"])
                elif not ours:
                    sys.exit("romdat.py: the BIOS set %s is not in the list as it is: run with MAME" % name)
                else:
                    sys.exit("romdat.py: MAME's %s has no file with CRC %s" % (name, crc))
    # (a file is named as MAME names it in that set, where game.cfg's name is another: the port finds a file by its CRC,
    # and a ROM manager should not rename a set's files that MAME reads)
    # (several files of a set may have one CRC: a name of the CRC's not taken already)
    for name, one in found.items():
        named = {}
        for attrs in listed.get(name, {}).get("roms", []):
            named.setdefault(attrs["crc"], []).append(attrs["name"])
        cfg_names = {file for file, _ in one["files"]}
        taken, files_ = set(), []
        for file, crc in one["files"]:
            if file not in named.get(crc, [file]):
                file = next((other for other in named[crc] if other not in taken and other not in cfg_names), file)
            taken.add(file)
            files_.append((file, crc))
        one["files"] = files_
    missing = {crc for one in found.values() for _, crc in one["files"] if crc not in hashes}
    if missing and not check:
        for crc, value in scan(roms, missing).items():
            hashes[crc] = value
        missing -= set(hashes)
    if missing:
        sets_ = sorted({name for name, one in found.items() for _, crc in one["files"] if crc in missing})
        sys.exit("romdat.py: no size or SHA-1 for %d files (sets %s): run tools/romdat.py with MAME, and the sets in "
                 "--roms FOLDER" % (len(missing), ", ".join(sets_)))
    # (a disc's SHA-1: MAME's, else game.cfg's gdrom_sha1)
    for name, one in found.items():
        theirs = {d["name"]: d.get("sha1", "") for d in listed.get(name, {}).get("disks", [])}
        one["disks"] = [(d, theirs.get(d) or sha1) for d, sha1 in one["disks"]]
        for d, sha1 in one["disks"]:
            if not re.fullmatch("[0-9a-f]{40}", sha1):
                sys.exit("romdat.py: no SHA-1 for the disc %s of set %s" % (d, name))

    lines = ['<?xml version="1.0" encoding="UTF-8"?>',
             '<!DOCTYPE datafile PUBLIC "-//Logiqx//DTD ROM Management Datafile//EN" "http://www.logiqx.com/Dats/datafile.dtd">',
             "<!-- Made by tools/romdat.py from games/*/game.cfg and runtime/romset.cpp: change those, not this. -->",
             "<datafile>", "\t<header>", "\t\t<name>Naomicomp</name>",
             "\t\t<description>Naomicomp: the ROM sets its games play, and the files it reads of each</description>",
             "\t\t<version>%s</version>" % esc(version),
             "\t\t<author>tmcleroy</author>",
             "\t\t<homepage>%s</homepage>" % HOME, "\t\t<url>%s</url>" % HOME, "\t</header>"]
    for name in sorted(found):
        one = found[name]
        machine = listed.get(name, {})
        parent = one["parent"]
        head = '\t<game name="%s"' % esc(name)
        if one["bios"]:
            head += ' isbios="yes"'
        if parent:
            head += ' cloneof="%s" romof="%s"' % (esc(parent), esc(parent))
        elif machine.get("romof") in found:
            # (the BIOS set, as MAME has it: naomi or awbios. A GD-ROM game's is naomigd in MAME, which the port does not
            # read, and a set that names no BIOS here keeps no romof)
            head += ' romof="%s"' % esc(machine["romof"])
        lines.append(head + ">")
        lines.append("\t\t<description>%s</description>" % esc(machine.get("description") or one["description"]))
        year = machine.get("year", "")
        maker = machine.get("manufacturer", "")
        if year:
            lines.append("\t\t<year>%s</year>" % esc(year))
        if maker:
            lines.append("\t\t<manufacturer>%s</manufacturer>" % esc(maker))
        # (a file the parent has too, by its CRC: named as the parent's is, merge)
        theirs = found.get(parent, {}).get("files", []) if parent else []
        for file, crc in one["files"]:
            size, sha1 = hashes[crc]
            rom = '\t\t<rom name="%s"' % esc(file)
            same = [f for f, c in theirs if c == crc]
            if same:
                rom += ' merge="%s"' % esc(file if file in same else same[0])
            lines.append(rom + ' size="%s" crc="%s" sha1="%s"/>' % (size, crc, sha1))
        for disk, sha1 in one["disks"]:
            lines.append('\t\t<disk name="%s" sha1="%s"/>' % (esc(disk), sha1))
        lines.append("\t</game>")
    lines.append("</datafile>")
    return "\n".join(lines) + "\n", len(found)


def check_parents(dat):
    """Each game.cfg whose set is a clone names its parent (rom_parent): the port looks in that zip for the files a split
    set leaves out, and for the whole game in a merged collection"""
    parents = {game.get("name"): game.get("cloneof", "") for game in ET.fromstring(dat.encode("utf-8")).iter("game")}
    wrong = []
    for path in sorted(glob.glob(os.path.join(ROOT, "games", "*", "game.cfg"))):
        cfg = read_cfg(path)
        parent = parents.get(cfg["rom_set"], "")
        if parent and parent not in cfg.get("rom_parent", "").split():
            wrong.append("%s: rom_parent is \"%s\", and %s's parent is %s" %
                         (os.path.relpath(path, ROOT), cfg.get("rom_parent", ""), cfg["rom_set"], parent))
    if wrong:
        sys.exit("romdat.py: " + "\n".join(wrong))


def main():
    args = sys.argv[1:]
    check = "--check" in args
    roms = os.path.join(ROOT, "..", "naomi-roms")
    if "--roms" in args:
        roms = args[args.index("--roms") + 1]
    out = args[args.index("--out") + 1] if "--out" in args else None
    version = args[args.index("--version") + 1] if "--version" in args else default_version()
    text, count = build(check or bool(out), roms, version)
    check_parents(text)
    if out:
        parent = os.path.dirname(os.path.abspath(out))
        if parent:
            os.makedirs(parent, exist_ok=True)
        with open(out, "w", encoding="utf-8") as f:
            f.write(text)
        return
    if check:
        try:
            with open(OUT, encoding="utf-8") as f:
                same = f.read() == text
        except OSError:
            same = False
        if not same:
            sys.exit("romdat.py: dat/naomicomp.dat is not as the games list their sets: run tools/romdat.py")
        print("romdat.py: dat/naomicomp.dat is as the games list their sets")
        return
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "w", encoding="utf-8") as f:
        f.write(text)
    print("romdat.py: wrote dat/naomicomp.dat, %d sets" % count)


main()
