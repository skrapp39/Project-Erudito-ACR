# AC: Advanced Puppeteering System (`ACR_APS`)

> **Classic Assassin's Creed Puppeteering, expanded — not automated.**

`AC: Advanced Puppeteering System` (`ACR_APS`) is an engine-level parkour and movement overhaul for **Assassin's Creed Revelations (`v1.03` PC)**. Built on **172 verified ASLR-safe x86 runtime hooks** inside `ACRSP.exe`, it preserves the manual agency, precision, and skill ceiling of the original AC1–Revelations Puppeteering philosophy while pairing it with modern traversal fluidity, direct vault chaining, interruptible wall-runs, world-locked wall-hang ejects, free-hang bar swings, and live `F10` tuning.

---

## Key Features

- **Classic Agency First:** Manual `LT` (Close / Controlled Jog) vs `RT` (Far / Athletic Sprint) context, explicit `A` Force-Foot, `B` Force-Grab / Dive-to-Hang, `X` Freeform, and zero forced magnetic handholding.
- **5-Layer Context Router:**
  - **Global:** `L3` Hold Eagle Vision, `R3` Tap Lock-On / Hold Reset Camera, Mid-Air `B` Alone Breakfall / Hookblade / Zipline Catch.
  - **Roam (`!LT && !RT`):** 100% vanilla exploration + `L3` Tap Stealth Crouch toggle + `RB` Tap Hang Vault-Up.
  - **Combat:** 100% vanilla combat passthrough (mod yields automatically).
  - **Chase (`LT + RT`):** Auto-Freerun flow + `L3` Tap Fast Roll.
  - **Parkour (`LT` or `RT`):** Full directional targeting solver, contextual jumps, direct vaults, flips, rolls, interruptible wall-runs, and bar swings.
- **Interruptible Wall-Runs & World-Locked Ejects:** Tap `A` or flick the Left Stick sideways/away mid-wall-run to kick off immediately without waiting for wall grab; 360-degree stick flick-and-release wall-hang ejects stay locked in world space across the windup.
- **Direct Vault Engine (`Kong` / `Dash` / `360` / `Double-Kong`):** Direct ground & roof-lip vaults, `LT` roof-lip vault-down (auto 180° hang on big drops) vs `RT` roof-lip jump + air-vault, Stage-2 air-vault blends, mid-vault `RB` Double-Kong loop, and full mid-vault exit controls (`B+RT` Grab, `B+LT` 180° Hang, `X` Freeform, `A` Jump-Cut, `LB` Flip).
- **1-Click Standalone Installer (`ACR_APS_Launcher.exe`):**
  - Pure C# Scimitar v25 + LZO2A direct `DataPC.forge` patcher (no AnvilToolkit required; **zero** vanilla game files redistributed).
  - Automatic pristine `DataPC.forge.parkour_backup` creation & **1-click Restore Vanilla**.
  - Built-in **31-key Player Settings UI** (`ACR_APS.ini`, live reload in-game via `F10`) and optional **Camera 9403 Overhaul** toggle.
  - **Modular `.acrhf` Hotfix Engine:** Drag & drop future `.acrhf` hotfixes onto the launcher — ASI updates apply in `<1 second` without touching `DataPC.forge`, with 1-click rollback.

---

## Requirements

- **Assassin's Creed Revelations** PC (`ACRSP.exe` v1.03 — Steam or Ubisoft Connect; automatically verified by PE signature before patching).
- **Windows 10 / 11** (.NET Framework 4.x, pre-installed on Windows).
- **Recommended:** Cap the game to **60 FPS** (via GPU control panel or `ModernFixes.asi`) for consistent jump, vault, flip, and bar-swing physics timing.

---

## Quick Installation

1. Download **`AC_Advanced_Puppeteering_System.zip`** from the [Releases](../../releases) page.
2. Close **Assassin's Creed Revelations** if it is running.
3. Extract the archive and run **`ACR_APS_Launcher.exe`**.
4. Confirm your game directory (auto-detected) and click **`Install / Update Base`**.
5. Click **`Launch ACR`** and play!

### Applying `.acrhf` Hotfixes
- Download any `ACR_APS_HF*.acrhf` hotfix release.
- Drag & drop the `.acrhf` file onto **`ACR_APS_Launcher.exe`** (or open the **Hotfixes** tab and click **Apply Hotfix**).
- To revert, click **Rollback Last Hotfix** anytime.

### Uninstalling / Restoring Vanilla
- Open **`ACR_APS_Launcher.exe`** and click **`Restore Vanilla`**. Your `DataPC.forge` is restored byte-for-byte from `DataPC.forge.parkour_backup`, and co-installed ASI mods (such as `ModernFixes.asi`) are left completely untouched.

---

## 5-Layer Controller Reference (Xbox / XInput)

| Layer / Context | Input | Action |
|---|---|---|
| **Global** | `L3` Hold | Eagle Vision |
| **Global** | `R3` Tap / Hold | Target Lock-On / Reset Camera |
| **Global** | Mid-Air `B` Alone | Breakfall / Hookblade Reach / Zipline Catch (`!LT && !RT`) |
| **Roam** (`!LT && !RT`) | `L3` Tap | Toggle Stealth Crouch |
| **Roam** (`!LT && !RT`) | `B` Tap / 2x Tap | Grab Ledge / Drop Down |
| **Roam Hang** | `RB` Tap / Hold | Vault UP onto ledge or bar / Weapon Wheel |
| **Combat** | Any | 100% Vanilla Combat |
| **Chase** (`LT + RT`) | `L3` Tap | Auto-Freerun + Fast Roll |
| **Parkour** (`LT` / `RT`) | `LT` / `RT` | Jog (Close / Controlled) vs Sprint (Far / Athletic) |
| **Parkour** (`LT` / `RT`) | `A` Tap / Hold | Contextual Jump / Force-Foot |
| **Parkour** (`LT` / `RT`) | `B` Hold / `X` Hold | Force-Grab & Dive-to-Hang / Freeform Jump |
| **Parkour** (`LT` / `RT`) | `L3` Tap | Roll / Mid-Air Breakfall |
| **Wall-Run / Wall-Hang** | `A` or Stick Flick | Mid-Wall-Run instant kick-off / 360° Wall-Hang eject |
| **Flips** (`LT\|RT + LB`) | `LB` Tap / `LB + X/Y/B` | Quick-Flip / Flip Style 1 / 2 / 3 |
| **Vaults** (`LT\|RT + RB`) | `RB` Tap / `RB + X/B/Y` | Vault / Kong / Dash / 360 (Mid-Vault `RB` = Double-Kong) |
| **Roof Lips** (`RB`) | `LT + RB` / `RT + RB` | Vault-Down (auto 180° Hang on big drops) / Jump + Air-Vault |
| **Mid-Vault Exits** | `B+RT` / `B+LT` / `X` / `A` / `LB` | Grab / 180° Hang / Freeform / Jump-Cut / Flip |
| **Bar Swing** | Triggers + Stick / `Y` Tap | Pump Swing & Release / Horse Flip 180° |

**In-Game Hotkeys:** `F10` hot-reloads `scripts/ACR_APS.ini` live without restarting; `F9` runs optional 5-second stick calibration.

---

## Repository Structure & Building from Source

This repository contains **100% original source code** — zero copyrighted game files or `.forge` archives are stored in git.

```text
src/
  acr_aps.cpp              # ASI DllMain, hook cave init, INI/log bootstrap
  v4_state.h               # RuntimeState, IniConfig, INI parser & logging
  v4_primitives.h          # Alias classifiers, White Room safety, Roll, Crouch
  v4_targeting.h           # Unified LT/RT spatial solver, vaults, grabs & arcs
  v4_tricks.h              # Flips, direct vaults, air blends & SubmitAction router
  v4_router.h              # 5-Layer controller router & free-hang bar swing
  v4_hooks.h               # 172 verified ASLR-safe x86 hook trampolines
  *_alias_table.inc        # Verified Anvil alias lookup tables
  ACR_APS_Launcher.cs      # Standalone .NET WinForms Installer & .acrhf Hotfix Manager
tools/
  build_release_asi.py     # Builds stripped 32-bit x86 ACR_APS.asi + player ACR_APS.ini
```

### Build `ACR_APS.asi` (32-bit MinGW-w64 Clang + Python 3.10+)
```bash
python tools/build_release_asi.py --out dist
```
Optionally verify all 172 hook site bytes & PE `.reloc` non-overlap against your local `ACRSP.exe`:
```bash
python tools/build_release_asi.py --out dist --acrsp-exe "C:\Path\To\ACRSP.exe"
```

---

## Credits, Attribution & License
- **Author & System Design:** `skrapp39` — Copyright (C) 2026 `skrapp39`.
- **License (GNU GPLv3):** All original source code in this repository (`src/`, `tools/`) is licensed under the **[GNU General Public License v3.0](LICENSE)**. You are free to use, study, share, and build upon it — **provided you preserve credit/copyright notices and release any modified or derivative works open-source under GPLv3 as well** (no closed-source forks or paywalled lock-ins).
- **Kamzik123 — [AnvilToolkit](https://github.com/Kamzik123/AnvilToolkit-Resources):** Scimitar v25 `.forge`, `.Animation`, `.ActionBlock`, and Camera tooling/research that made Phase-2 asset work and direct patching possible.
- **ThirteenAG — Ultimate ASI Loader (`dinput8.dll`):** Bundled in the standalone launcher (installed only if absent) to load `ACR_APS.asi`.
- **HenryPDT** *(with contributors **RandomCOG**, **michaelm1221**, and **animusdrifter**)* — **Definitive Parkour Mod (`Definitive_ACR`):** Huge respect to HenryPDT and the Definitive Parkour team — their groundbreaking `ACRSP.exe` reverse-engineering and parkour hook research cracked the door wide open for classic AC modding and directly inspired the journey that led to this clean-sheet 172-hook C++ overhaul.
- **venvyl:** Huge thanks for supplying donor animation files and helping pave the way for bringing AC Unity traversal motion into classic AC.
- **WaryBubbles:** Live battle-testing, feedback, and stress-testing of the 5-layer Puppeteering controls.
- **nietzchivelli — Modern Fixes (`ModernFixes.asi`):** Recommended 60 FPS / modern compatibility companion mod for Assassin's Creed Revelations (not bundled).
- **AnvilToolkit & AC Modding Community:** Ongoing reverse-engineering and animation-porting breakthroughs across classic Assassin's Creed titles.
- **Ubisoft Montreal:** Original AC1–Revelations Puppeteering design philosophy, Anvil engine, and Assassin's Creed Revelations & Unity animations. This is an unofficial, non-commercial community modification containing zero original Ubisoft `.forge` archives.
