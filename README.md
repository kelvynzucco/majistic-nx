<div align="center">

<img src="tools/switch/icon/majin_icon.png" alt="Majistic NX" width="180">

# Majistic NX

**Lean, performance-first native Nintendo Switch port and static recompilation of *Majin and the Forsaken Kingdom* (Xbox 360) via [ReXGlue](https://github.com/rexglue/rexglue-sdk), [reNut](https://github.com/masterspike52/reNut), and [deko3d](https://github.com/devkitPro/deko3d).**

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/Platform-Nintendo%20Switch%20(Horizon%20OS)-E60012.svg)]()
[![Windows PC](https://img.shields.io/badge/Windows%20PC-majistic--recomp-0078D6.svg)](https://github.com/kelvynzucco/majistic-recomp)
[![Graphics](https://img.shields.io/badge/Graphics-reNut%20%2B%20plume%20%2B%20deko3d-1f8a4c.svg)]()
[![Performance](https://img.shields.io/badge/Stock%20Clocks-30%20FPS%20Target-2EA44F.svg)]()
[![Edition](https://img.shields.io/badge/Edition-PAL%200.0.0.3-eab308.svg)]()

Real Switch Hardware · Stock Clocks 30 FPS · 540p–648p Handheld DRS + SMAA + 720p HUD · 4-Core LTO+PGO · In-Game Quick Menu

<br>

<a href="https://kelvynzucco.github.io/majistic-nx/"><img src="https://img.shields.io/badge/%E2%96%B6%20OPEN%20WEB%20INSTALLER-Build%20Switch%20Package%20in%20Browser-1f8a4c?style=for-the-badge&logo=githubpages&logoColor=white" alt="Open Web Installer" height="42"></a>

<br>

<a href="https://buymeacoffee.com/majistic"><img src="https://cdn.buymeacoffee.com/buttons/v2/default-yellow.png" alt="Buy Me A Coffee" height="42"></a>

</div>

---

> [!WARNING]
> **ACTIVE DEVELOPMENT (CAMPAIGN SOAK TESTING IN PROGRESS):**
> **Majistic NX** is playable on real Nintendo Switch hardware at **stock clocks** (`1020 MHz` CPU, `460.8 MHz` handheld GPU) via Custom Firmware (**Atmosphère**) and a **39-bit Sphaira forwarder** (4-core mode). While gameplay, saving/loading, XMA2 audio, shaders, and the in-game menu are validated on real hardware, full multi-hour campaign soak testing is still underway — expect occasional edge-case bugs.

---

## Legal, Copyright & Fair Use Notice

> [!IMPORTANT]
> **STRICT ZERO-ASSET DISTRIBUTION POLICY:**
> This repository (including both `main` and `gh-pages`) distributes **NO game assets, ISO disk images, executables (`default.xex`), proprietary Xenos shader microcode, textures, audio, dialogue, video, or copyrighted game binaries**.
> Users and testers **MUST** provide their own legally acquired copy of ***Majin and the Forsaken Kingdom* (European / PAL `0.0.0.3`)**. All executable unpacking, disc verification, clean-room shader extraction, and `deko3d` shader compilation run **strictly locally** inside the user's browser or PC toolchain.

> [!NOTE]
> **NO AFFILIATION DISCLAIMER:**
> **Majistic NX** is an independent, non-commercial, open-source preservation and static recompilation project. The authors and contributors have **ABSOLUTELY NO affiliation, relationship, association, sponsorship, or endorsement with Bandai Namco Entertainment Inc., Game Republic, Microsoft Corporation, Nintendo Co., Ltd., or any of their parent companies, subsidiaries, or affiliates**.
> All trademarks, service marks, trade names, product names, logos, and registered trademarks appearing in this repository are the property of their respective owners.

---

## Overview

**Majistic NX** is the dedicated Nintendo Switch port of the 2010 action-adventure classic ***Majin and the Forsaken Kingdom*** (originally developed by Game Republic and published by Bandai Namco for the Xbox 360). Built directly on **[`ChanseyIsTheBest/renut_nx_ultimate_base`](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base)** (`ReXGlue v0.10.0` + Horizon OS + `reNut` + `plume` + `deko3d` + `uam`), it translates all **34,251 PowerPC functions** into native AArch64 code optimized specifically for Nintendo Switch **stock clocks**.

> [!TIP]
> **LOOKING FOR THE WINDOWS PC VERSION?**
> Check out **[majistic-recomp](https://github.com/kelvynzucco/majistic-recomp)** — the desktop Windows x64 port featuring Vulkan rendering, 60/Uncapped FPS, upscaling, and a Tauri v2 desktop launcher!

Unlike the PC port, **Majistic NX** focuses strictly on a **lean, locked 30 FPS (`33.33 ms`, `swap interval 2`)** experience on real Nintendo Switch hardware without overclocking:
- **Real-hardware stock-clock 30 FPS (`~29.5–29.9 fps` sustained mean):** Achieved through 4-core Switch scheduling, 442 indirect-call promotions, 242 verified hot-function machine/CRT copies, and SDK-inclusive **LTO + PGO** trained directly on console.
- **Handheld DRS (`540p–648p`) + SMAA + Native `720p` HUD & Docked `720p`:** Hooks HexaEngine's final composite pass (`76E9325EF6938202`) so 3D scales smoothly while Scaleform UI/text stay razor-sharp at native resolution.
- **Clean-room browser Web Installer (`https://kelvynzucco.github.io/majistic-nx/`):** Select your own Xbox 360 `.iso` (or extracted folder) in Chrome, Edge, or Firefox — extracts all 711 disc shaders, builds a 3 MB zstd `deko3d_glsl.bin`, precompiles **2,772 DKSH variants** via `uam.wasm` (`0` gameplay compile stutters), builds `vfs_index_game_root.bin`, and streams a ready-to-extract `majistic-nx.zip`.
- **Lean 4-tab In-Game Quick Menu (`L + R + (-)`):** `Settings | Achievements | Controls | Credits` — live toggles for resolution/DRS, SMAA, DoF, Glare & Bloom, Sun God-Rays, Ambient Dust/Smoke, Ground Foliage, Draw Distance, Camera FOV, independent Text/Voice language, FPS/Frametime HUD, 2-step Clean Exit, and automatic `majin.toml` persistence.
- **Native Nintendo Switch Button Prompts (`Kenney.nl` CC0):** Replaces all 36 Xbox 360 Scaleform button icons with crisp `128×128` RGBA8 Switch prompts (`Switch (Auto)` mirroring Letters/Position layout live, `Switch (Letters)`, `Switch (Position)`, or `Xbox 360`).
- **Hardened Switch handheld input & clean saves/audio:** Single-player Joy-Con rail-flicker resilience (`input_shared_assignment`, `input_switch_handheld_single`, `input_keep_p1_connected`), PAL `GetOverlappedResult` save-completion fix, and stutter-free XMA2 audio (`0` underruns).

---

## Supported Game Edition

| Region / Edition | Executable Version | Title ID | Media ID | XDK Build | Support Status |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **European / PAL** | `0.0.0.3` | `4E4D0816` | `67BD87EF` | `2.0.11164.0` | **Supported & Verified on Real Switch Hardware** |

*Majistic NX targets the **European / PAL (`0.0.0.3`)** edition exclusively for maximum built-in language coverage (English, Português, Español, Français, Deutsch, Italiano, Nederlands, Русский) and single-binary maintainability. All **34,251 PowerPC functions** are recompiled with **zero unresolved branch targets**.*

---

## Quick Install (Clean-Room Web Installer)

No compiler or devkitPro toolchain is required to play on your Switch:

1. Open **[https://kelvynzucco.github.io/majistic-nx/](https://kelvynzucco.github.io/majistic-nx/)** in **Chrome, Edge, or Firefox**.
2. Select your own Xbox 360 **`.iso`** disc image of *Majin and the Forsaken Kingdom* (**European / PAL `0.0.0.3`**) or its extracted folder (`default.xex` + `finalizedXBox360/`).
3. Keep **"Compile the shaders for the Switch here"** enabled (recommended) and click **`Create majistic-nx.zip`** — everything runs locally in your browser.
4. Extract `majistic-nx.zip` to the root of your Nintendo Switch microSD card (`sdmc:/switch/majistic-nx/`).
5. On your Switch, open **Sphaira**, select **`majistic-nx`**, press **X** → **Install Forwarder**, verify **Address Space** is set to **39-bit** (unlocks ~3.2 GB RAM + 4 CPU cores), create the forwarder, and launch from the **Home Screen**.

> [!IMPORTANT]
> **SAVE DATA BACKUP NOTE:**
> Your saves and achievements are stored inside **`sdmc:/switch/majistic-nx/renut/`** (saves under `renut/B13EBABEBABEBABE/4E4D0816/` and achievements under `renut/achievements/`), and your settings live in **`majin.toml`**.
> When updating to a newer build, **back up `renut/` and `majin.toml`** before deleting files — or simply extract the new zip over the existing folder (the generated zip never overwrites `renut/` or `majin.toml`).

---

## Key Technical Highlights

### 1. Native `reNut` + `plume` + `deko3d` Renderer (Stock-Clock 30 FPS)
- **Direct-to-metal Maxwell GM20B submission:** Uses `deko3d` (zero Mesa/NVK overhead) with hardware Zcull, compressed depth targets, lock-free command staging (`renut stage` / `renut submit` offloaded onto Core 3), store-card dirty tracking, and tight Switch memory governors (`256 MB` texture reserve, `128 MB` stream cache).
- **Handheld DRS + SMAA + Native 720p HUD:** Runs handheld dynamic resolution (`540p–648p` with `29.0 ms` CPU-aware GPU budget and `3.5 s / 2.5 ms` step-up hysteresis), SMAA, Depth of Field, and optimized Bloom (`0.8`, starburst streaks off) while keeping Scaleform HUD/UI crisp at `1280×720`.
- **Real-hardware telemetry (`renut_029`–`035.log`):** `29.88–30.02 fps` sustained average at stock clocks (`1020 MHz` CPU / `460.8 MHz` handheld GPU), `0` errors, `0` OOMs, `0` audio underruns, and `0` runtime `uam` compiles.

### 2. Clean-Room Shader Pipeline (`XenosRecomp` → `uam` DKSH) & Web Installer
- **Zero copyrighted shader distribution:** The release Switch NRO (`-DBANJO_RENUT_RELEASE_SHADERS=ON`, `75.07 MB`) contains **zero disc shaders** and **zero SPIR-V** — only the 25 runtime-compiled Scaleform GFx / WMV shaders that do not exist in any disc file.
- **Browser-side extraction & precompilation:** The unified installer on this repository's `gh-pages` branch extracts all 711 disc shader containers (`68` in `default.xex` + `643` across `93` `majin_pak` records in `HexaEngineXbox.knl`, `start.pak`, `eff.pak`, `static.pak`), translates them via `renut_hlsl.wasm` + `dxc_web.wasm` + `spirv_cross.wasm` + Pyodide passes into a `3 MB` zstd `deko3d_glsl.bin`, and compiles all **2,772 DKSH variants** with `uam.wasm`.
- **Fast Single-Container VFS & SD I/O Caching:** Packs all 11,309 disc assets into a single contiguous 512-byte sector-aligned `game_root/game_root.vfs` (`RXVFS001`, ~2.22 GiB) beside `game_root/default.xex` — reducing the Switch package to **6 files total** (~1 minute USB MTP transfer instead of ~20–30 minutes for 11,310 loose files) with instant ~14 ms TOC mount, pooled 4-handle Switch-safe I/O, shared 64 MB RAM range cache, and seamless backwards compatibility with extracted `finalizedXBox360/` folders.

### 3. HexaEngine Relief Hooks, Visual Tuning & Camera FOV Sync
- **Post-Processing Gates (`majin_post_effects.cpp`):** Mid-assembly hooks in `SysKemumaki` (`sub_821A00E0`) provide live toggles for Depth of Field, Glare & Bloom (`Off` / `Low` / `Balanced` / `Full`), Bloom Star Streaks, Tyndall Sun God-Rays, Pause Distortion, and Tepeu Ambient Dust/Smoke (preserving Area 2 rain).
- **Draw Distance & Instanced Foliage (`majin_draw_distance.cpp`):** Quadratic world/foliage distance scaling (`50%`–`100%`, default `70%`) plus instanced ground-grass density control (`majin_foliage_density`, preserving tree canopies and architecture) and shadow-cascade far scaling.
- **Camera FOV & Frustum/PSSM Sync (`majin_camera_fov.cpp`):** 22 PAL `0.0.0.3` hooks synchronizing camera field of view (`0.80x`–`1.00x`) with frustum and shadow-cascade culling.

### 4. Lean In-Game Quick Menu (`L + R + (-)`) & Switch Button Prompts
- **4 clean tabs (`Settings | Achievements | Controls | Credits`):** Single-player unified `Controls` tab (with `input_shared_assignment = true` merging handheld Joy-Cons, detached Joy-Cons, and Pro Controllers into Player 1), localized across 12 languages.
- **Live Kenney.nl Switch Button Prompts (`majin_switch_prompts.cpp`):** 64-bit FNV-1a matched at texture upload time (`0` steady-state per-frame overhead), swapping live between `Switch (Auto)`, `Switch (Letters)`, `Switch (Position)`, and `Xbox 360`.
- **Live FPS/Frametime HUD & Safe Exit:** Toggleable `%.1f FPS (%.1f ms)` overlay (`banjo_show_fps`, zero idle overhead when off) and 2-step confirmed Clean Exit (`#exit`) that flushes `majin.toml` before exiting cleanly to Horizon OS.

### 5. ARM64 Codegen, Hot-Function Copies & SDK-Inclusive LTO + PGO
- **Empirical census-cleared CPU tuning (`docs/majin-near-exact.md`):** `BLUR_FPCR_ONE_MODE=ON` (~180.6k `msr fpcr/s` eliminated), `BLUR_NEAR_EXACT=ON` (with `REX_NX_FCMP_NO_UN` safely skipped), `442` indirect-call promotions (`86.3%` coverage, `51.18M` calls verified with `0` diffs), and 3 threading fast paths.
- **Verified machine copies + Hardware PGO:** Hand-nativized XDK `memset`/`memcpy` + `240` in-place localized hot copies (~91% guest CPU coverage; `29.19M` guard comparisons, `0` diffs) compiled with full SDK+App **LTO + PGO** (`582` `.gcda` files trained on real Switch hardware, `0` coverage mismatches).

---

## SD Card Directory Architecture

```text
sdmc:/switch/majistic-nx/
├── majistic-nx.nro                # Clean-room Switch LTO+PGO executable (0 disc shaders)
├── majin.toml                     # Player settings (auto-created & persisted by Quick Menu)
├── deko3d_glsl.bin                # Locally generated zstd GLSL shader package (~3 MB)
├── deko3d_shaders.bin             # Locally precompiled Maxwell DKSH shader cache
├── pipeline_list.bin              # Recorded pipeline state keys for startup prebuild
├── game_root/
│   ├── default.xex                # PAL 0.0.0.3 Xbox 360 executable
│   └── game_root.vfs              # Single contiguous RXVFS001 container (11,309 game files; loose finalizedXBox360/ also supported)
├── renut/                         # User save data & achievements (BACK UP BEFORE WIPING!)
│   ├── B13EBABEBABEBABE/4E4D0816/ # Save slots (save00..02.dat + Headers)
│   └── achievements/              # Unlocked achievements
└── logs/                          # Runtime logs (renut_*.log, rex/)
```

---

## Controls Reference

| Action | Switch (Default Letters) | Switch (Xbox Position) |
| :--- | :--- | :--- |
| **Move** | Left Stick | Left Stick |
| **Camera** | Right Stick | Right Stick |
| **Jump / Confirm** | **A** | **B** (bottom) |
| **Run / Dash / Back** | **B** | **A** (right) |
| **Attack** | **X** | **Y** (left) |
| **Roll / Evade** | **Y** | **X** (top) |
| **Crouch** | **ZL** | **ZL** |
| **Command Partner (Majin)** | **ZR** | **ZR** |
| **Throw Mode / Roar** | **L** | **L** |
| **Special Ability** | **R** | **R** |
| **D-Pad Navigation** | D-Pad | D-Pad |
| **In-Game Status / Pause** | **+** (Plus) | **+** (Plus) |
| **Map** | **-** (Minus) | **-** (Minus) |
| **In-Game Quick Menu** | **Hold `L + R + (-)`** *(configurable)* | **Hold `L + R + (-)`** *(configurable)* |

*Every individual button can be remapped live in the **`Controls`** tab of the Quick Menu, and **`Button Prompts`** automatically syncs on-screen Switch icons with your chosen layout.*

---

## Building from Source

Full build instructions, shader translation steps, and PGO/LTO workflows are documented in [`docs/building.md`](docs/building.md) and [`docs/PORTING_PLAN.md`](docs/PORTING_PLAN.md).

### Prerequisites
1. **Windows 10/11 (x64)** with **Visual Studio 2022** (C++ x64 tools, VS-bundled Clang, CMake 3.25+, Ninja)
2. **Python 3.12+** (with `xxhash` and `Pillow`) and **Git**
3. **devkitPro (`C:\devkitPro`)** with `devkitA64`, `libnx`, `deko3d`, `switch-tools`, `uam`, and portlibs (`switch-zlib`, `switch-libopus`, `switch-ffmpeg`)
4. Your own legally acquired **European / PAL (`0.0.0.3`)** copy of *Majin and the Forsaken Kingdom* (`app/assets/default.xex` + extracted `finalizedXBox360/`, gitignored)

### Quick Build Summary
```powershell
# 1. Clone the repository
git clone https://github.com/kelvynzucco/majistic-nx.git
cd majistic-nx

# 2. Build host ReXGlue codegen and generate PPC C++ sources
tools\build_host.bat rexglue
powershell -File tools\codegen.ps1
python tools\post_codegen.py

# 3. Extract & translate shaders locally from your PAL 0.0.0.3 copy
python tools\majin_shader_files.py --image out\renut_image.bin --game "<path-to-PAL-disc>" --out out\renut_shader_dump --scan-all --write-records out\majin_records.json
powershell -File tools\switch_shaders.ps1
python tools\renut_release_shaders.py --keep out\majin_records.json

# 4. Build the clean-room Switch LTO+PGO release NRO (app/out/switch-pgo-use/renut.nro)
tools\build_switch_release.bat
```

---

## Credits & Acknowledgments

- **[Majistic Recomp](https://github.com/kelvynzucco/majistic-recomp):** Upstream Windows PC static recompilation, PAL `0.0.0.3` function analysis seeds, HexaEngine reverse-engineering research (`SysKemumaki`, `draw_distance`, `camera_fov`, `timing`), and XMA2 fixes.
- **[ChanseyIsTheBest](https://github.com/ChanseyIsTheBest) — [`renut_nx_ultimate_base`](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base) & [`renut_nx_ultimate_installer`](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_installer):** Unified Horizon OS + `reNut`/`plume`/`deko3d` Switch port base, 4-core forwarder layout, post-codegen ARM64 passes, hot-function workflow, in-game menu framework, PGO/profiler pipeline, and clean-room browser installer (`banjo-nx`, `sa2-nx`, `futari-nx`, `culdcept-nx`, `rr6-nx`, `sasrt-nx`, `blur-nx`, `peggle2-nx`, `deadpool-nx`).
- **[reNut](https://github.com/masterspike52/reNut)** (`masterspike52` & `reNut`): Direct3D9-level Xenos renderer.
- **[ReXGlue SDK](https://github.com/rexglue/rexglue-sdk)** (`Tom Clay`) & **[Xenia](https://xenia.jp)** (`Ben Vanik` & contributors): Xbox 360 PowerPC static recompilation, kernel, and audio emulation.
- **[XenosRecomp](https://github.com/hedge-dev/XenosRecomp)** (`hedge-dev` & contributors): Xenos shader microcode to HLSL translator.
- **Upstream Switch Ports & Community Research:** `nfsmw-nx` (`StevensND`), `masseffect-nx` (`NebadasSwifty`), `NFSMW-Recompiled` (`madelrandel-blip`), `Ridge Racer 6 Recomp` (`Sirhalo23`), plus ideas from `ds2-nx` (`VasilkovND`), `Budokai3-nx` (`ramonDias07`), `Dunwall` (`VibePorter`), `naruto-rise-of-a-ninja-nx` (`malinkin-s`), `condemnedCOx360-Port-Switch` (`ipungsx`), and `usf4-nx` (`Thorhax`).
- **Switch Toolchain & Graphics Stack:** [`devkitPro`](https://devkitpro.org) (`devkitA64`, `libnx`, `deko3d`, `switch-tools`), [`plume`](https://github.com/renderbag/plume), [`uam`](https://github.com/devkitPro/uam) (with `SwitchWakerHD` patches & `Mesa`), `SPIRV-Cross`, `DXC`, `glslang`, `SPIRV-Tools`, `VMA`, `SMAA`, `SaltyNX`/`Reverse-NX`.
- **[Kenney.nl Input Prompts 1.5A](https://kenney.nl/assets/input-prompts) (CC0 1.0):** Nintendo Switch button prompt icons embedded in the NRO (license in [`LICENSES/kenney-input-prompts.txt`](LICENSES/kenney-input-prompts.txt)).
- **UI, Fonts & Libraries:** `Dear ImGui`, Switch System Font, `ProggyTiny`, `Roboto`, `Karla`, `Cousine`, `FFmpeg`, `libopus`, `libmspack`, `LZ4`, `ZXC`, `rapidhash`, `zlib`, `Zstandard`, `xxHash`, `SIMDe`, `fmt`, `spdlog`, `toml++`, `o1heap`, `utfcpp`, `CLI11`, `SDL3` (PC).
- **Game Republic & Bandai Namco Entertainment:** The original developers and publishers of *Majin and the Forsaken Kingdom*.

See [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) for the complete list of upstream licenses and notices.

---

## Support the Project

If you enjoy **Majistic NX** or **Majistic Recomp** and would like to support ongoing research and development:

<a href="https://kelvynzucco.github.io/majistic-nx/"><img src="https://img.shields.io/badge/%E2%96%B6%20OPEN%20WEB%20INSTALLER-Build%20Switch%20Package%20in%20Browser-1f8a4c?style=for-the-badge&logo=githubpages&logoColor=white" alt="Open Web Installer" height="42"></a>

<br>

<a href="https://buymeacoffee.com/majistic"><img src="https://cdn.buymeacoffee.com/buttons/v2/default-yellow.png" alt="Buy Me A Coffee" height="42"></a>

---

## License

This project is licensed under the **GNU General Public License v3.0 (GPLv3)**. You are free to use, modify, and distribute this software under the terms of the GNU General Public License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version.
See the [`LICENSE`](LICENSE) file for the full text, and [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) / [`LICENSES/`](LICENSES/) for upstream third-party licenses.
