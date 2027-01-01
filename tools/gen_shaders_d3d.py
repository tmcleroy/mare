#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""The GPU renderers' shaders for Direct3D 12 (Windows): the ones already made as SPIR-V, made HLSL with spirv-cross and
compiled to DXBC, shader model 5.1, with Windows' own compiler (d3dcompiler_47.dll, in every Windows since 8.1). SDL draws with
Direct3D 12 or Vulkan on Windows, whichever the PC has: without these only Vulkan, which some drivers lack.
The .inc files written are committed, so building needs neither tool.

  python3 tools/gen_shaders_d3d.py hlsl FOLDER       on a machine with spirv-cross: FOLDER/*.hlsl
  powershell -File compile.ps1                       on Windows, in FOLDER (written there too): *.dxbc
  python3 tools/gen_shaders_d3d.py inc FOLDER        frontend/shaders_d3d.inc, naomi/video/shaders_d3d.inc and SDL's own
                                                     (tools/release/sdl/D3D12_Blit.h: tools/release/patch_sdl.py says why)

  python3 tools/gen_shaders_d3d.py check             fails if a shader's SPIR-V changed since (tools/release/windows.sh runs it)

Run it again after tools/gen_shaders.py or naomi/tools/gen_shaders.py.
"""
import hashlib
import json
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
MADE = {  # (what is written: where it comes from, and the shaders used of it; the names of both boards' differ in no other way)
    "frontend/shaders_d3d.inc": (("frontend/shaders.inc", ("full_vert", "picture_frag", "overlay_frag", "backdrop_frag")),
                                 ("frontend/shaders_zn.inc", ("screen_zn_frag",))),
    "naomi/video/shaders_d3d.inc": (("naomi/video/shaders.inc", ("pvr_vert", "pvr_frag", "present_vert", "present_frag", "hud_frag",
                                                                 "backdrop_frag", "deflicker_frag")),),
}
SDL = ROOT / "tools/release/sdl"
SDL_SHADERS = {"FullscreenVert": "vert", "BlitFrom2D": "frag", "BlitFrom2DArray": "frag", "BlitFrom3D": "frag", "BlitFromCube": "frag",
               "BlitFromCubeArray": "frag"}
COMPILE = r"""Add-Type @'
using System; using System.Runtime.InteropServices;
public class D3D {
  [DllImport("d3dcompiler_47.dll", CharSet = CharSet.Ansi)] public static extern int D3DCompile(byte[] src, IntPtr size, string name, IntPtr defines,
    IntPtr include, string entry, string target, uint flags1, uint flags2, out IntPtr code, out IntPtr errors);
  delegate IntPtr GetPointer(IntPtr self); delegate IntPtr GetSize(IntPtr self);
  public static byte[] Bytes(IntPtr blob) {
    IntPtr table = Marshal.ReadIntPtr(blob);
    var p = (GetPointer)Marshal.GetDelegateForFunctionPointer(Marshal.ReadIntPtr(table, 3 * IntPtr.Size), typeof(GetPointer));
    var n = (GetSize)Marshal.GetDelegateForFunctionPointer(Marshal.ReadIntPtr(table, 4 * IntPtr.Size), typeof(GetSize));
    byte[] data = new byte[(int)n(blob)]; Marshal.Copy(p(blob), data, 0, data.Length); return data;
  }
}
'@
$bad = 0
foreach ($f in Get-ChildItem $PSScriptRoot -Filter *.hlsl) {
  $src = [IO.File]::ReadAllBytes($f.FullName); $code = [IntPtr]::Zero; $errors = [IntPtr]::Zero
  $target = if ($f.BaseName -like '*_vert') { 'vs_5_1' } else { 'ps_5_1' }
  # (0x8000: optimised most)
  $r = [D3D]::D3DCompile($src, [IntPtr]$src.Length, $f.Name, [IntPtr]::Zero, [IntPtr]::Zero, 'main', $target, 0x8000, 0, [ref]$code, [ref]$errors)
  if ($r -ne 0) { $bad++; "$($f.Name): FAILED 0x$('{0:X8}' -f $r)"; [Text.Encoding]::ASCII.GetString([D3D]::Bytes($errors)); continue }
  $made = [D3D]::Bytes($code); [IO.File]::WriteAllBytes((Join-Path $PSScriptRoot "$($f.BaseName).dxbc"), $made); "$($f.Name): $($made.Length) bytes"
}
exit $bad
"""


def named(out, name):
    return out.split("/")[0] + "." + name  # (both have a backdrop)


def spirv(source, name):
    found = re.search(rf"k_{name}_spirv\[\] = \{{([^}}]*)\}}", (ROOT / source).read_text())
    if not found:
        sys.exit(f"{source}: no k_{name}_spirv")
    return bytes(int(b, 0) for b in found[1].replace("\n", " ").split(",") if b.strip())


# What a file is made from, as its comment has it
def made_from(out):
    return hashlib.sha256(b"".join(spirv(source, name) for source, names in MADE[out] for name in names)).hexdigest()


def check():
    old = [out for out in MADE if f"// From SPIR-V {made_from(out)}\n" not in (ROOT / out).read_text()]
    if old:
        sys.exit(f"{', '.join(old)}: older than the SPIR-V it is made from: run tools/gen_shaders_d3d.py again (its top says how)")


def hlsl(folder):
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "from.json").write_text(json.dumps({out: made_from(out) for out in MADE}))
    for out, sources in MADE.items():
        for source, names in sources:
            for name in names:
                spv = folder / "shader.spv"
                spv.write_bytes(spirv(source, name))
                made = subprocess.run(["spirv-cross", "--hlsl", "--shader-model", "51", str(spv)], capture_output=True, text=True)
                if made.returncode:
                    sys.exit(f"{name}: spirv-cross: {made.stderr}")
                (folder / (named(out, name) + ".hlsl")).write_text(made.stdout)
                spv.unlink()
    for name, stage in SDL_SHADERS.items():
        (folder / f"sdl.{name}_{stage}.hlsl").write_text(f"#define {name} main\n" + (SDL / "D3D_Blit.hlsl").read_text())
    (folder / "compile.ps1").write_text(COMPILE)


def inc(folder):
    source_of = json.loads((folder / "from.json").read_text())
    for out, sources in MADE.items():
        lines = ["// SPDX-License-Identifier: GPL-3.0-only", "// Copyright (C) 2026 Tommy McLeroy. Part of MARE.",
                 "// Generated by tools/gen_shaders_d3d.py. Do not edit.", f"// From SPIR-V {source_of[out]}", ""]
        for _, names in sources:
            for name in names:
                data = (folder / (named(out, name) + ".dxbc")).read_bytes()
                lines.append(f"constexpr unsigned char k_{name}_dxbc[] = {{{', '.join(f'0x{b:02x}' for b in data)}}};")
        (ROOT / out).write_text("\n".join(lines) + "\n")
        print("wrote", out)
    lines = ["// SDL's src/gpu/d3d12/D3D12_Blit.h with its shaders as DXBC, shader model 5.1, not DXIL (zlib licence, https://libsdl.org).",
             "// Generated by tools/gen_shaders_d3d.py from D3D_Blit.hlsl. Do not edit."]
    for name, stage in SDL_SHADERS.items():
        data = (folder / f"sdl.{name}_{stage}.dxbc").read_bytes()
        lines.append(f"const unsigned char g_{name}[] = {{{', '.join(str(b) for b in data)}}};")
    (SDL / "D3D12_Blit.h").write_text("\n".join(lines) + "\n")
    print("wrote tools/release/sdl/D3D12_Blit.h")


if sys.argv[1:] == ["check"]:
    check()
elif len(sys.argv) == 3 and sys.argv[1] in ("hlsl", "inc"):
    (hlsl if sys.argv[1] == "hlsl" else inc)(pathlib.Path(sys.argv[2]))
else:
    sys.exit(__doc__)
