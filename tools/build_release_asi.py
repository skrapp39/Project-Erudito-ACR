#!/usr/bin/env python3
"""
build_release_asi.py — Standalone public builder for Project Erudito (ACR_Erudito.asi).

Compiles the stripped 32-bit x86 public release ACR_Erudito.asi (0 exports, 0 COFF symbols,
0 debug sections, zeroed PE TimeDateStamp) and generates the matching 32-key player ACR_Erudito.ini.

Requirements:
  - Python 3.10+
  - 32-bit MinGW-w64 Clang (`i686-w64-mingw32-clang++` in PATH)

Usage:
  python tools/build_release_asi.py --out dist
  python tools/build_release_asi.py --out dist --acrsp-exe "C:\\Path\\To\\ACRSP.exe"
"""
from __future__ import annotations

import argparse
import hashlib
import pathlib
import re
import struct
import subprocess

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC_DIR = REPO_ROOT / "src"
CPP_SRC = SRC_DIR / "acr_erudito.cpp"
HOOKS_H = SRC_DIR / "v4_hooks.h"
ASI_VERSION = "v6.17"


def _rva_to_raw_fn(exe: bytes):
    e_lfanew = struct.unpack_from("<I", exe, 0x3C)[0]
    nsec = struct.unpack_from("<H", exe, e_lfanew + 6)[0]
    opt_sz = struct.unpack_from("<H", exe, e_lfanew + 20)[0]
    sec_off = e_lfanew + 24 + opt_sz
    secs = []
    for i in range(nsec):
        _nm, vsz, va, rsz, rptr = struct.unpack_from("<8sIIII", exe, sec_off + i * 40)[:5]
        secs.append((va, max(vsz, rsz), rptr))

    def conv(rva: int) -> int:
        for va, sz, rptr in secs:
            if va <= rva < va + sz:
                return rptr + (rva - va)
        raise ValueError(f"Bad RVA 0x{rva:x}")

    return conv


def verify_hooks_against_exe(src_text: str, acrsp_path: pathlib.Path) -> tuple[int, int]:
    defs = re.findall(r'CHECK_HOOK\(\s*0x([0-9A-Fa-f]+)\s*,\s*"([0-9A-Fa-f\s]+)"\s*\)', src_text)
    assert len(defs) == 176, f"Expected 176 CHECK_HOOK entries, found {len(defs)}"
    ro_defs = re.findall(r'VerifySiteBytes\(\s*0x([0-9A-Fa-f]+)\s*,\s*"([0-9A-Fa-f\s]+)"\s*,\s*false\s*\)', src_text)
    assert len(ro_defs) == 29, f"Expected 29 read-only callee checks, found {len(ro_defs)}"

    with acrsp_path.open("rb") as fp:
        hdr = fp.read(4096)
        rva_to_raw = _rva_to_raw_fn(hdr)
        fp.seek(rva_to_raw(0xBBC866))
        sig_val = struct.unpack("<I", fp.read(4))[0]
        assert sig_val == 0xFF602516, f"Unexpected ACRSP.exe signature 0x{sig_val:08x} (expected v1.03)"

        for rva_hex, bytes_hex in ro_defs:
            rva = int(rva_hex, 16)
            exp = bytes.fromhex(bytes_hex.replace(" ", ""))
            fp.seek(rva_to_raw(rva))
            got = fp.read(len(exp))
            assert got == exp, f"Read-only callee mismatch at +0x{rva:x}"

        seen = set()
        hook_ranges: list[tuple[int, int]] = []
        for rva_hex, bytes_hex in defs:
            rva = int(rva_hex, 16)
            assert rva not in seen, f"Duplicate hook RVA 0x{rva:x}"
            seen.add(rva)
            exp = bytes.fromhex(bytes_hex.replace(" ", ""))
            fp.seek(rva_to_raw(rva))
            got = fp.read(len(exp))
            assert got == exp, f"Hook byte mismatch at +0x{rva:x}"
            hook_ranges.append((rva, rva + len(exp)))

        e_lfanew = struct.unpack_from("<I", hdr, 0x3C)[0]
        opt_off = e_lfanew + 24
        reloc_rva, reloc_sz = struct.unpack_from("<II", hdr, opt_off + 96 + 5 * 8)
        if reloc_rva and reloc_sz:
            fp.seek(rva_to_raw(reloc_rva))
            reloc_data = fp.read(reloc_sz)
            pos = 0
            while pos + 8 <= len(reloc_data):
                page_rva, blk_sz = struct.unpack_from("<II", reloc_data, pos)
                if blk_sz < 8:
                    break
                for k in range((blk_sz - 8) // 2):
                    ent = struct.unpack_from("<H", reloc_data, pos + 8 + k * 2)[0]
                    if (ent >> 12) == 3:
                        rr = page_rva + (ent & 0xFFF)
                        for hs, he in hook_ranges:
                            assert not (rr < he and (rr + 4) > hs), f"Reloc overlap at +0x{rr:x}"
                pos += blk_sz
    return len(defs), len(ro_defs)


def write_player_ini(dst: pathlib.Path) -> None:
    lines = [
        "; ============================================================================",
        f"; ACR_Erudito.ini -- Project Erudito {ASI_VERSION} (Public Release Player Settings)",
        "; Press F10 in-game to hot-reload settings without restarting ACR.",
        "; Press F9 in-game for optional 5-second stick push/flick calibration.",
        ";",
        "; Controls Quick Reference (Xbox / XInput):",
        ";   Global          : L3 Hold = Eagle Vision | R3 Tap = Lock-On | R3 Hold = Reset Camera",
        ";                     Mid-Air B Alone = Breakfall / Hookblade Reach / Zipline Catch (!LT && !RT)",
        ";   Roam (no LT/RT) : 100% Vanilla + L3 Tap = Crouch Toggle | B Tap/Double-Tap = Grab/Drop",
        ";                     Roam Hang RB Tap = Vault UP onto ledge/bar (Hold RB = Weapon Wheel)",
        ";   Combat          : 100% Vanilla Combat",
        ";   Chase (LT + RT) : Auto-Freerun + L3 Tap = Fast Roll",
        ";   Parkour (LT|RT) : LT = Jog (Close/Controlled) | RT = Sprint (Far/Athletic)",
        ";                     A = Contextual Jump (tap) / Force-Foot (hold)",
        ";                     B = Force-Grab / Dive-to-Hang (hold) | X = Freeform (hold) | L3 Tap = Roll / Breakfall",
        ";                     Wall-Run: Tap A or Flick Left Stick sideways/away mid-entry to kick off immediately",
        ";                     Wall-Hang: 360-deg Stick Flick-and-Release to eject in any direction",
        ";   Flips (LT|RT)+LB: Tap LB = Quick-Flip (Ground/Wall/Bar/Mid-Air) | Hold LB + Tap X/Y/B = Flip 1/2/3",
        ";   Vault (LT|RT)+RB: Tap RB = Vault (or Hold RB + Tap X/B/Y = Kong/Dash/360) | Mid-Vault RB = Double-Kong",
        ";                     LT Roof Lip = Vault-Down (auto 180 Hang on big drops) | RT Roof Lip = Jump + Air-Vault",
        ";                     Mid-Vault Exit: B+RT Grab | B+LT 180 Hang | X Freeform | A Jump-Cut | LB Flip",
        ";   Bar Swing       : Triggers pump swing | Left Stick / Flick directs release | Y Tap = Horse Flip 180",
        "; ============================================================================",
        "",
        "[General]",
        "Enabled = 1",
        "HotReloadVK = 0x79",
        "",
        "[Movement]",
        "WalkScale = 1.00",
        "JogScale = 0.92",
        "SprintScale = 1.06",
        "ChaseScale = 1.10",
        "JogPlayRate = 1.03",
        "SprintPlayRate = 1.05",
        "GroundTurnRateWalk = 16.00",
        "GroundTurnRateJog = 15.50",
        "GroundTurnRateSprint = 15.00",
        "GroundTurnStepCadence = 1.00",
        "StickDeadzone = 0.12",
        "",
        "[Calibration]",
        "AutoCalibrate = 1",
        "CalibrateHotkeyVK = 0x78",
        "",
        "[Controls]",
        "L3EagleHoldTicks = 15",
        "R3CamHoldTicks = 14",
        "BHoldForceGrabTicks = 11",
        "BDoubleTapTicks = 18",
        "AutoJump = 1",
        "AutoFreerunGateTicks = 0",
        "AutoFreerunIdleDecayTicks = 0",
        "GateWallClimbToATap = 0",
        "QuickTrickTapTicks = 14",
        "AHoldForceFootTicks = 12",
        "DisableStumble = 1",
        "",
        "[Targeting]",
        "DynamicHeadLookAt = 1",
        "CamNeutralDeg = -5.0",
        "",
        "[Swing]",
        "SwingRequireStickRelease = 0",
        "AllowStandOnPoles = 1",
        "",
        "[Vaults]",
        "VaultVariantTapTicks = 18",
        "VaultAirTimingTicks = 45",
    ]
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(("\r\n".join(lines) + "\r\n").encode("utf-8"))


def sha256_file(path: pathlib.Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest().upper()


def main() -> int:
    ap = argparse.ArgumentParser(description="Build public release ACR_Erudito.asi from source")
    ap.add_argument("--out", type=pathlib.Path, default=REPO_ROOT / "dist", help="Output directory")
    ap.add_argument("--acrsp-exe", type=pathlib.Path, default=None, help="Optional ACRSP.exe v1.03 to verify all 177 hook bytes")
    args = ap.parse_args()

    if args.acrsp_exe is not None:
        combined = HOOKS_H.read_text(encoding="utf-8") + "\n" + CPP_SRC.read_text(encoding="utf-8")
        n_hooks, n_ro = verify_hooks_against_exe(combined, args.acrsp_exe)
        print(f"HOOK_BYTES_VERIFY_PASS: sites={n_hooks}/{n_hooks} ro_callees={n_ro}/{n_ro} reloc_overlaps=0")

    args.out.mkdir(parents=True, exist_ok=True)
    out_asi = args.out / "ACR_Erudito.asi"
    out_ini = args.out / "ACR_Erudito.ini"

    cmd = [
        "i686-w64-mingw32-clang++",
        "-DACR_TESTER_BUILD=1",
        "-DACR_PUBLIC_RELEASE=1",
        "-std=c++17",
        "-O2",
        "-s",
        "-fno-rtti",
        "-fno-exceptions",
        "-fvisibility=hidden",
        "-ffunction-sections",
        "-fdata-sections",
        f"-ffile-prefix-map={SRC_DIR}=.",
        f"-ffile-prefix-map={SRC_DIR.as_posix()}=.",
        "-mstackrealign",
        "-Wall",
        "-Wextra",
        "-Werror",
        "-shared",
        "-static",
        "-static-libgcc",
        "-static-libstdc++",
        "-Wl,--gc-sections",
        "-Wl,--exclude-all-symbols",
        "-Wl,--strip-all",
        "-o",
        str(out_asi),
        str(CPP_SRC),
        "-lkernel32",
        "-luser32",
    ]
    res = subprocess.run(cmd, capture_output=True, text=True)
    if res.stdout:
        print(res.stdout.strip())
    if res.stderr:
        print(res.stderr.strip())
    if res.returncode != 0:
        return res.returncode

    raw_pe = bytearray(out_asi.read_bytes())
    e_lfanew = struct.unpack_from("<I", raw_pe, 0x3C)[0]
    struct.pack_into("<I", raw_pe, e_lfanew + 8, 0)
    out_asi.write_bytes(bytes(raw_pe))

    write_player_ini(out_ini)
    print(f"BUILD_OK: {out_asi.name} ({out_asi.stat().st_size:,} B) SHA256={sha256_file(out_asi)}")
    print(f"BUILD_OK: {out_ini.name} ({out_ini.stat().st_size:,} B) SHA256={sha256_file(out_ini)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
