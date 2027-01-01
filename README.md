# Project Erudito (`ACR_Erudito`)

> **Classic Assassin's Creed movement, unlocked — not automated.**

`Project Erudito` (`ACR_Erudito`) is an engine-level parkour and movement overhaul for **Assassin's Creed Revelations (`v1.03` PC)**. Built on **176 verified ASLR-safe x86 runtime hooks** inside `ACRSP.exe`, it preserves the manual agency, precision, and skill ceiling of the original AC1–Revelations manual movement philosophy while pairing it with modern traversal fluidity, instant grab-settle ejects, direct vault chaining, interruptible wall-runs, world-locked wall-hang ejects, free-hang bar swings, and live `F10` tuning.

---

## Key Features

- **Classic Agency First:** Manual `LT` (Close / Controlled Jog) vs `RT` (Far / Athletic Sprint) context, explicit `A` Force-Foot, `B` Force-Grab / Dive-to-Hang, `X` Freeform, and zero forced magnetic handholding.
- **5-Layer Context Router:**
  - **Global:** `L3` Hold Eagle Vision, `R3` Tap Lock-On / Hold Reset Camera, Mid-Air `B` Alone Breakfall / Hookblade / Zipline Catch.
  - **Roam (`!LT && !RT`):** 100% vanilla exploration + `L3` Tap Stealth Crouch toggle + `RB` Tap Hang Vault-Up.
  - **Combat:** 100% vanilla combat passthrough (mod yields automatically).
  - **Chase (`LT + RT`):** Auto-Freerun flow + `L3` Tap Fast Roll.
  - **Parkour (`LT` or `RT`):** Full directional targeting solver, contextual jumps, direct vaults, flips, rolls, interruptible wall-runs, and bar swings.
- **Instant Grab-Settle Breakout, Interruptible Wall-Runs & World-Locked Ejects:** Tap `A` or flick the Left Stick sideways/away mid-wall-run to kick off immediately without waiting for wall grab; wall-catch (`35ms`) and intermediate grab-to-grab climb steps (`60ms`) break straight into Anvil's native `0.20s` bone-weight blend (`1.25x` push-off windup) on fast snap-back 360° stick flicks; heavy dangling-feet drop-grabs are gated cleanly to extreme `5.50m+` drops so normal `2.5–5.5m` drops plant feet cleanly on the wall.
- **Direct Vault Engine (`Kong` / `Dash` / `360` / `Double-Kong`):** Direct ground & roof-lip vaults, `LT` roof-lip vault-down (auto 180° hang on big drops) vs `RT` roof-lip jump + air-vault, Stage-2 air-vault blends, mid-vault `RB` Double-Kong loop, and full mid-vault exit controls (`B+RT` Grab, `B+LT` 180° Hang, `X` Freeform, `A` Jump-Cut, `LB` Flip).
- **1-Click Standalone Installer (`ACR_Erudito_Launcher.exe`):**
  - Pure C# Scimitar v25 + LZO2A direct `DataPC.forge` patcher (no AnvilToolkit required; **zero** vanilla game files redistributed).
  - Automatic pristine `DataPC.forge.parkour_backup` creation & **1-click Restore Vanilla**.
  - Built-in **32-key Player Settings UI** (`ACR_Erudito.ini`, live reload in-game via `F10`), optional **Camera 9403 Overhaul** toggle, and **External Camera Auto-Detect + Bounded `CamNeutralDeg` Scaling (`[-14.0°, +4.0°]`)** so vanilla or third-party camera mods automatically calibrate vertical jump-band pitch.
  - **Mods & Merge Tab (AnvilToolkit-Safe OID Merging):** Auto-detects co-installed `scripts/*.asi` plugins, external Forge camera mods, and pre-installed Forge mods, toggles external camera preservation automatically when an external camera is found, and imports Nexus/AnvilToolkit `.data` outfit/model mods (including obfuscated v1.2.8 repacks) at the OID level — preserving all custom meshes/textures while layering Project Erudito parkour overrides cleanly on top across future `.acrhf` hotfixes.
  - **Modular `.acrhf` Hotfix Engine:** Drag & drop future `.acrhf` hotfixes onto the launcher — ASI updates apply in `<1 second` without touching `DataPC.forge`, with 1-click rollback.

---

## Requirements

- **Assassin's Creed Revelations** PC (`ACRSP.exe` v1.03 — Steam or Ubisoft Connect; automatically verified by PE signature before patching).
- **Windows 10 / 11** (.NET Framework 4.x, pre-installed on Windows).
- **Recommended:** Cap the game to **60 FPS** (via GPU control panel or `ModernFixes.asi`) for consistent jump, vault, flip, and bar-swing physics timing.

---

## Quick Installation

1. Download **`Project_Erudito_ACR.zip`** from the [Releases](../../releases) page.
2. Close **Assassin's Creed Revelations** if it is running.
3. Extract the archive and run **`ACR_Erudito_Launcher.exe`**.
4. Confirm your game directory (auto-detected) and click **`Install / Update Base`**.
5. Click **`Launch ACR`** and play!

### Applying `.acrhf` Hotfixes
- Download any `ACR_Erudito_HF*.acrhf` hotfix release.
- Drag & drop the `.acrhf` file onto **`ACR_Erudito_Launcher.exe`** (or open the **Hotfixes** tab and click **Apply Hotfix**).
- To revert, click **Rollback Last Hotfix** anytime.

### Uninstalling / Restoring Vanilla
- Open **`ACR_Erudito_Launcher.exe`** and click **`Restore Vanilla`**. Your `DataPC.forge` is restored byte-for-byte from `DataPC.forge.parkour_backup`, and co-installed ASI mods (such as `ModernFixes.asi`) are left completely untouched.

---

## Compatibility & Mod Overwrite Caution

> **Please read before combining Project Erudito with other mods** — Project Erudito supports OID-level outfit merging and external camera preservation, **not** universal automatic merging of arbitrary third-party Forge packs.

| Mod Type | Compatibility & Safe Install Order |
|---|---|
| **Nexus Outfit / Skin Mods (`.data`)** | **Compatible (two safe paths):** (1) Already installed in `DataPC.forge` *before* installing Erudito (our installer preserves all mesh/texture OIDs automatically), **OR** (2) Added *after* Erudito via the Launcher's **Mods & Merge** tab (auto-preserved across all future `.acrhf` hotfixes). **Caution:** Importing a `.data` skin raw via AnvilToolkit *after* Erudito overwrites our 6 Ezio locomotion OIDs on that outfit — click **Apply & Merge** in our Launcher to put them right back on top of your skin. |
| **External Camera Mods (Forge `9403` / `.asi`)** | **Compatible (choose one):** Our Launcher auto-detects external Forge `9403` camera mods (and `*cam*`/`*fov*` ASIs), defaults **Preserve External Camera Mod** ON, and auto-calibrates `CamNeutralDeg` (clamped `[-14.0°, +4.0°]`) so parkour pitch bands match your camera. We do **not** merge two custom camera packs together — use either Erudito Camera 9403 or your external camera mod. Importing a raw FID `29` (`Game Bootstrap`) pack via AnvilToolkit *after* Erudito will overwrite our 108 Arno locomotion clips until you re-run **Apply & Merge** with External Camera Preservation ON. |
| **Competing Parkour / Animation Overhauls (`FID 30` / parkour `.asi`)** | **Incompatible — do NOT stack:** Other movement/parkour `.asi` plugins (e.g. `Definitive_ACR`, other parkour hooks) hook the same `ACRSP.exe` functions and will conflict or crash. Other `DataPC.forge` **FID `30` (`Game Fix`)** animation overhauls will overwrite Erudito's 966 parkour/vault/flip subfiles (or vice-versa). Remove competing parkour `.asi` plugins before launching. |
| **Utility `.asi` Plugins (`ModernFixes.asi`, FPS, Ultrawide, Reshade)** | **Compatible:** Untouched by the Launcher (`dinput8.dll` and co-installed `.asi` files are preserved on both install and uninstall). |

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

**In-Game Hotkeys:** `F10` hot-reloads `scripts/ACR_Erudito.ini` live without restarting; `F9` runs optional 5-second stick calibration.

---

## Repository Structure & Building from Source

This repository contains **100% original source code** — zero copyrighted game files or `.forge` archives are stored in git.

```text
src/
  acr_erudito.cpp              # ASI DllMain, hook cave init, INI/log bootstrap
  v4_state.h               # RuntimeState, IniConfig, INI parser & logging
  v4_primitives.h          # Alias classifiers, White Room safety, Roll, Crouch
  v4_targeting.h           # Unified LT/RT spatial solver, vaults, grabs & arcs
  v4_tricks.h              # Flips, direct vaults, air blends & SubmitAction router
  v4_router.h              # 5-Layer controller router & free-hang bar swing
  v4_hooks.h               # 176 verified ASLR-safe x86 hook trampolines
  *_alias_table.inc        # Verified Anvil alias lookup tables
  ACR_Erudito_Launcher.cs      # Standalone .NET WinForms Installer & .acrhf Hotfix Manager
tools/
  build_release_asi.py     # Builds stripped 32-bit x86 ACR_Erudito.asi + player ACR_Erudito.ini
```

### Build `ACR_Erudito.asi` (32-bit MinGW-w64 Clang + Python 3.10+)
```bash
python tools/build_release_asi.py --out dist
```
Optionally verify all 176 hook site bytes & PE `.reloc` non-overlap against your local `ACRSP.exe`:
```bash
python tools/build_release_asi.py --out dist --acrsp-exe "C:\Path\To\ACRSP.exe"
```

---

## Credits, Attribution & License
- **Author & System Design:** `skrapp39` — Copyright (C) 2026 `skrapp39`.
- **License (GNU GPLv3):** All original source code in this repository (`src/`, `tools/`) is licensed under the **[GNU General Public License v3.0](LICENSE)**. You are free to use, study, share, and build upon it — **provided you preserve credit/copyright notices and release any modified or derivative works open-source under GPLv3 as well** (no closed-source forks or paywalled lock-ins).
- **Kamzik123 — [AnvilToolkit](https://github.com/Kamzik123/AnvilToolkit-Resources):** Scimitar v25 `.forge`, `.Animation`, `.ActionBlock`, and Camera tooling/research that made Phase-2 asset work and direct patching possible.
- **ThirteenAG — Ultimate ASI Loader (`dinput8.dll`):** Bundled in the standalone launcher (installed only if absent) to load `ACR_Erudito.asi`.
- **HenryPDT** *(with contributors **RandomCOG**, **michaelm1221**, and **animusdrifter**)* — **Definitive Parkour Mod (`Definitive_ACR`):** Pioneering early `ACRSP.exe` parkour reverse-engineering and foundational hook research that helped spark this project before the clean-sheet 176-hook C++ rewrite.
- **venvyl:** Animation donor groundwork (cleaned-up AC / rooftop / ally animation IDs and skeletons) and inspiration for bringing modern AC traversal motion into classic AC.
- **WaryBubbles:** Live battle-testing, feedback, and stress-testing of the 5-layer parkour controls.
- **nietzchivelli — Modern Fixes (`ModernFixes.asi`):** Recommended 60 FPS / modern compatibility companion mod for Assassin's Creed Revelations (not bundled).
- **AnvilToolkit & AC Modding Community:** Ongoing reverse-engineering and animation-porting breakthroughs across classic Assassin's Creed titles.
- **Ubisoft Montreal:** Original AC1–Revelations movement design philosophy, Anvil engine, and Assassin's Creed Revelations, Unity, Mirage & Shadows animations. This is an unofficial, non-commercial community modification containing zero original Ubisoft `.forge` archives.
