# Majistic NX

**Lean, performance-first native Nintendo Switch port of *Majin and the Forsaken Kingdom* (Xbox 360) via [ReXGlue](https://github.com/rexglue/rexglue-sdk) static recompilation and [reNut](https://github.com/masterspike52/reNut) on [deko3d](https://github.com/devkitPro/deko3d).**

[![Target Platform](https://img.shields.io/badge/Platform-Nintendo%20Switch%20(Horizon%20OS)-E60012.svg)]()
[![Renderer](https://img.shields.io/badge/Graphics-reNut%20%2B%20plume%20%2B%20deko3d-0078D6.svg)]()
[![Performance Target](https://img.shields.io/badge/Target-Stable%2030%20FPS%20%40%20Stock%20Clocks-2EA44F.svg)]()
[![Web Installer](https://img.shields.io/badge/Web%20Installer-Live%20on%20GitHub%20Pages-4ade80.svg)](https://kelvynzucco.github.io/majistic-nx/)

> [!TIP]
> **Clean-Room Web Installer:** Build your Nintendo Switch package directly in your browser from your own **European / PAL `0.0.0.3`** Xbox 360 `.iso` (or extracted folder) at **[https://kelvynzucco.github.io/majistic-nx/](https://kelvynzucco.github.io/majistic-nx/)** (hosted on this repository's `gh-pages` branch). Nothing is uploaded — all extraction and shader compilation run strictly locally in your browser.

---

## Legal & Clean-Room Policy

> [!IMPORTANT]
> **STRICT ZERO-ASSET DISTRIBUTION POLICY:**
> This repository contains **NO game assets, ISO disk images, executables (`default.xex`), proprietary Xenos shader microcode, textures, audio, video, or copyrighted game binaries**.
> Users and developers **MUST** supply their own legally acquired Xbox 360 copy of ***Majin and the Forsaken Kingdom***. All static recompilation, code generation, and clean-room shader translation steps run **strictly locally** on the user's machine.

> [!NOTE]
> **NO AFFILIATION:** *Majistic NX* is an independent, non-commercial, open-source preservation project. It is not affiliated with, endorsed by, or associated with Bandai Namco Entertainment Inc., Game Republic, Microsoft Corporation, or Nintendo Co., Ltd. Running homebrew on a Nintendo Switch requires Custom Firmware (Atmosphère) launched via a 39-bit forwarder / title takeover.

---

## 1. Core Design Philosophy: Lean & Stock-Clock 30 FPS First

Unlike the desktop PC port ([`kelvynzucco/majistic-recomp`](https://github.com/kelvynzucco/majistic-recomp)), **Majistic NX does NOT carry over heavy PC graphical enhancements or >30 FPS mods**. Every architectural choice exists to guarantee a **locked, consistent 30 FPS (`33.33 ms` frame budget, `swap interval 2`) on real Nintendo Switch hardware at stock clocks** (`1020 MHz` Cortex-A57 CPU, `307.2–460.8 MHz` handheld GPU / `768 MHz` docked GPU).

### Intentionally Excluded from PC (`majistic-recomp`)
* **No external HD texture packs** (`texture-packs/`).
* **No heavy PC shader/shadow upgrades:** no `majin-bokeh-dof`, no multi-mode `majin-foliage-alpha-cutout`, no `majin-shadow-pcf-and-bias`, no `2x`/`4x` shadow map scaling (`vulkan-shadow-map-scale`), no high-res `sssm_uv_align` hacks, no compute De-Dither pass, no FXAA, no `2x`/`3x` draw resolution scaling, and no D3D12 backend.
* **No 60 FPS / Uncapped simulation patches:** keeping the original console's 30 FPS simulation cadence eliminates the need to port `step_fix.cpp`, `anim_speed.cpp`, and `frame_timer.cpp`.
* **No desktop launcher or heavy PC ImGui overlay:** no Tauri v2 launcher (`launcher/`) and no 3,000-line desktop settings menu / Kenney icon atlas (`in_game_menu.cpp`, `input_prompts_atlas.cpp`, `ui_fonts.cpp`). Replaced by a lean `.nro` + `majin.toml` + lightweight button-combo quick menu.

---

## 2. Recommended Architecture Stack

### Why `reNut` + `plume` + `deko3d` (Instead of Vulkan/NVK via `mesa-switch`)
Running Xenos GPU emulation (`GPU_PLUGINS xenos`) on the Switch yields only ~1–5 FPS and suffers from Horizon OS page-fault instability. Between the two native renderer families in the ReXGlue Switch ecosystem, **`reNut` on `deko3d`** is the chosen path for Majin:

| Dimension | `reNut` + `plume` + `deko3d` (**Chosen**) | `Vulkan / NVK` (`mesa-switch`) |
| :--- | :--- | :--- |
| **CPU Draw-Call Overhead** | Minimal direct-to-metal command submission — critical for Majin's **~650–1,088 draws/frame** on Cortex-A57 @ 1020 MHz | Higher driver abstraction overhead per draw call |
| **Binary & RAM Footprint** | Compact (~500 KB renderer base), leaving maximum RAM headroom under the ~3.2 GB title-takeover ceiling | Adds multi-MB Mesa/NVK driver code and runtime overhead |
| **Maxwell GM20B Features** | Direct access to hardware Zcull, tiled caching, lock-free render queue ring, dynamic resolution, and precompiled **DKSH** (`uam`) shaders | Indirect via Mesa NVK translation |
| **Stock-Clock 30 FPS Track Record** | Proven across demanding Xbox 360 titles (`blur-nx`, `sa2-nx`, `mgr-nx-deko`, `mk9-nx`, `asura-nx`, `ds1-nx`, `alice-nx`) | Frequently relies on higher clocks or heavier visual cuts |

### Starting Base: Clean `renut_nx_ultimate_base` (ReXGlue v0.10.0 + Horizon OS)
Start directly from **[`ChanseyIsTheBest/renut_nx_ultimate_base`](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base)** — the unified Horizon OS + ReXGlue v0.10.0 + `reNut`/`plume`/`deko3d` base consolidating universal fixes and optimizations from 15+ shipped Switch Xbox 360 ports (`katamari-nx`, `blur-nx`, `sa2-nx`, `kameo-nx`, `halo3-nx`, `sasrt-nx`, `rr6-nx`, `mk9-nx`, `dishonored-nx`, etc.).

Key capabilities gained out of the box:
* **4-Core CPU Mode** via a **39-bit Sphaira forwarder** (using `NetherSX2_nx`'s four-core layout) — unlocks Core 3 alongside Cores 0–2.
* **Memory governor** + pooled 8 MB guest thread stacks (`switch_guest_stack_mb`).
* **Post-codegen ARM64 optimization passes** (flush-mode flow, single-float lowering, NEON vector forms, `dcbz` → `DC ZVA`, stack forwarding) + **hot-function machine copies** with register-liveness verification (`cc_entry_census.py` / `cc_exit_census.py`) and automated guard builds.
* **SDK-inclusive LTO + PGO** build pipeline (`everyday NRO`, `guard NRO`, `LTO + PGO NRO`).
* **Offline / first-boot DKSH shader pipeline:** Xenos microcode → [`XenosRecomp`](https://github.com/hedge-dev/XenosRecomp) (HLSL) → SPIR-V → GLSL → [`uam`](https://github.com/devkitPro/uam) (**DKSH**), prebuilt via `tools/deko3d_variant_cache.py`.
* **Crash-safe save rotation** and browser-based clean-room installer foundation ([`renut_nx_ultimate_installer`](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_installer)).

---

## 3. SDK Hygiene Rule: Do NOT Adapt the 29 PC `ReIGlue` Patches

> [!WARNING]
> **CRITICAL ARCHITECTURAL RULE:** Although `majistic-recomp`'s `DEPENDENCIES.lock.json` references upstream `rexglue-sdk v0.10.0`, its active PC build pipeline (`scripts/prepare-sdk-source.ps1`) actually runs on the **`ReIGlue` fork with 29 patches** (mostly D3D12/Vulkan Xenos emulator optimizations and PC visual overrides).
>
> **Do NOT attempt to port or rebase those 29 patches onto the Switch.**

Instead, keep the Switch fork cleanly layered on **`renut_nx_ultimate_base` (ReXGlue v0.10.0 + Horizon OS)** and selectively import **ONLY the 4–5 Majin-critical non-graphical patches**:

| # | Patch / Module from `majistic-recomp` | Purpose | Action in `majistic-nx` |
| :-: | :--- | :--- | :--- |
| 1 | `codegen-nonvolatile-memory-accessors.patch` | Removes `volatile` from guest memory loads/stores so GCC/LLVM can promote values to registers, CSE, and DSE | **Verify first:** only apply if not already superseded by `renut_nx_ultimate_base`'s post-codegen passes |
| 2 | `xma-context.patch` + `empty_packet_recovery.h` | Recovers cleanly from empty XMA2 packets instead of dropping buffers or spamming errors | **Port (Mandatory)** — required for Majin audio stability |
| 3 | `xma-multistream-skip.patch` + `xma_packet_nav.h` | Fixes `skip_count` navigation across multi-stream XMA2 banks | **Port (Mandatory)** — prevents looping BGM from cutting out |
| 4 | `xgetlanguage-user-language.patch` | Explicit text/voice language selection independent of system locale | **Port (Recommended)** |
| 5 | `shared-memory-watch-page-bitmask.patch` | 1-bit-per-page watch mask + smaller watch buckets (256 KB vs 4 MB) | **Optional:** evaluate only if the active memory-watch path uses ReXGlue's `SharedMemory` buckets |

---

## 4. Empirical Majin Baseline (Measured on HexaEngine) vs. Switch Budgets

The figures below come directly from 25-minute continuous runtime logs and discovery audits of `majistic-recomp`, confirming why *Majin and the Forsaken Kingdom* is an unusually strong candidate for stock-clock 30 FPS on the Switch:

| Metric | Measured Majin Profile (HexaEngine) | Nintendo Switch Budget & Implication |
| :--- | :--- | :--- |
| **Executable (`default.xex`)** | `12.2 MB`, **34,247 PPC functions**, `0` unresolved branch targets, **`0` SEH (`__try`/`__except`) blocks** | Compact binary; clean static recompilation and fast LTO/PGO iteration |
| **Supported Edition** | **European / PAL (`0.0.0.3`, Media ID `67BD87EF`, Title ID `4E4D0816`) ONLY** | Single-edition focus eliminates dual-release address/hook rework while providing the widest set of built-in languages |
| **Resolve Readbacks / Memexport** | **`0.0` per frame** (`readback_memexport = false`, `0.0 ms` readback wait) | **Huge advantage:** eliminates CPU↔GPU stall traps that cripple other X360 ports |
| **Draw Calls / Frame** | `~250–340` indoors, `~650–900` avg outdoors, **`1,088` peak** | Feasible within `33.33 ms` on `deko3d`, especially combined with `draw_distance` foliage trimming |
| **Dynamic GPU Uploads / Frame** | **`~0.24–0.32 MB/frame`** | Very light memory-bus pressure |
| **Shader Universe** | **`~242–274` unique Xenos shaders** (`~266 KB` total microcode) stored in `static.pak`, `eff.pak`, `HexaEngineXbox.knl` | Tiny shader count; enables full clean-room offline/first-boot **DKSH** precompilation (`0` mid-gameplay shader stutter) |
| **Guest RAM Usage** | `~347–440 MB` active (`576 MB` peak committed) | Fits comfortably inside **~3.2 GB** usable Switch RAM (39-bit forwarder / title takeover) |
| **GPU Textures (Vanilla)** | `~204–328 MB` (~1,429 textures after 25 min, no eviction) | **Must cap with memory governor / eviction (~256–384 MB)** — never carry over PC's `4096/8192 MB` settings |
| **Render Targets (1x Vanilla)** | Estimated **`~100–170 MB`** at `720p`/`544p` + `1024` shadow map (vs. `671 MB` at PC 2x/1440p) | Total estimated Switch RAM footprint: **`~1.0–1.4 GB`** |
| **Game Data Size** | **`~2.72 GB`** extracted | FAT32-safe; optional LZ4 packing later |

---

## 5. Engineering Playbook for Stable 30 FPS at Stock Clocks

Hitting a locked **30 FPS (`33.33 ms`) at stock clocks** requires discipline across CPU, GPU, memory, and media simultaneously:

### A. CPU & Threading (Cortex-A57 @ 1020 MHz)
1. **Enable 4-Core Mode (39-Bit Sphaira Forwarder):**
   * Majin's engine spawns **4 worker threads** (`analysis-overrides.toml`) plus the main game thread, XMA2 audio thread, and GPU command thread.
   * Standard title takeover gives only 3 cores (Core 3 reserved for Horizon OS). Launching via a **39-bit Sphaira forwarder** with `renut_nx_ultimate_base`'s 4-core layout dramatically reduces thread contention on stock clocks.
2. **Thread Scheduling & Stack Hygiene:**
   * Keep guest threads on time-sliced priority (`0x3B`), persistent `pthread_create` (never `std::thread::detach()`), and pooled 8 MB guest stacks.
3. **Codegen & Compiler Flags (`devkitA64`):**
   * Eliminate `weak` `sub_XXXXXXXX` aliases (**direct calls**) to unlock cross-TU inlining.
   * Run `renut_nx_ultimate_base`'s post-codegen passes (non-volatile accessors, `DC ZVA`, single-float/NEON vectorization, stack forwarding).
   * Pass `-ffp-contract=off` where required for PPC→ARM64 FMA precision parity.
   * Emit proper ARM64 barriers (`dmb ish` / `std::atomic_thread_fence`) for PPC `sync`/`lwsync`/`eieio`.
4. **Eliminate Engine Busy-Waits:**
   * Profile spin-loops in HexaEngine (GPU/vblank/worker job synchronization) and replace them with real address/event/condvar waits so idle threads yield cores immediately.
5. **Hardware-Driven Hot-Function Optimization + SDK-Inclusive LTO & PGO:**
   * Profile on **real Switch hardware** (never rely on Switch emulators for CPU/GPU timing).
   * Train PGO profiles directly on console (`pgo/` and `pgo-inplace/`) covering title, open-world foliage areas, combat, and Majin interactions.
   * Build with **LTO + PGO including `sdk/`**, and apply verified machine copies / native rewrites to the top CPU hotspots (`cc_entry_census.py` + `cc_exit_census.py` + guard build validation).

### B. GPU, Fillrate & HexaEngine Relief Hooks (GM20B / `deko3d`)
1. **Resolution & Clocks:**
   * Target **`960×544`** (or **`720×400`** / dynamic resolution scaling, 16-pixel aligned) in handheld mode and **`1280×720`** (or dynamic up to `720p`) in docked mode.
   * Keep **MSAA off (`msaa_level = 1`)** and **SMAA off by default** until stock-clock GPU headroom is proven on hardware.
   * Always benchmark at stock clocks first; configure the official handheld GPU performance profile `0x92220008` (`460.8 MHz`) via `apmSetPerformanceConfiguration` where appropriate.
2. **Reuse Existing Majin Relief Hooks (Built to *Cut* Load on Switch):**
   * **Dynamic Draw Distance (`draw_distance.cpp` / `majin_draw_distance_scale`):** Already scales instanced vegetation (`mapXXX_ins`) quadratically (`0.5x` → `0.25x` foliage distance). Default to **`0.5–0.75`** in handheld mode (extendable lower if dense foliage zones dip below 30 FPS).
   * **Post-Processing Cutoff (`post_effects.cpp` / `SysKemumaki` at `sub_821A00E0`):** Disable **Depth of Field** (`+0x448` / `sub_821A4028`) and **Glare/Bloom** (`+0x3A4` / `sub_821A2C10`) by default on Switch to save full-screen render-target passes and fillrate.
3. **HexaEngine Rendering Specifics to Validate in `reNut`/`deko3d`:**
   * Vanilla `1024×1024` depth-only shadow maps (`clip_disable`, `vtx_xy_fmt`) and `SSSM` character shadow pass.
   * Vanilla foliage alpha-test & dither (`CMaterial` `blend_mode` `1` and `3`).
   * Clean-room extraction of the ~242–274 shaders from `static.pak`, `eff.pak`, and `HexaEngineXbox.knl` into a precompiled **DKSH** cache (`tools/deko3d_variant_cache.py`) so the Switch never compiles shaders mid-gameplay.
4. **Strict Frame Pacing:**
   * Lock to **30 FPS (`swap interval 2`)** to prevent uneven frame pacing and thermal spikes.

### C. Media, Audio & Known Portability Traps from `majistic-recomp`
* **Title Demo Video (`titledemo1.wmv`, ~96 MB WMV3):** Decoding WMV3 through recompiled PPC code will saturate a Cortex-A57 core. Either **skip cleanly** (alongside `majin_skip_intro_logos` in `timing.cpp`) or **transcode locally to H.265** in the user installer for Switch's hardware NVDEC decoder. *(In-game `DEMO` cutscenes run in the 3D engine and do not use FMV decoding.)*
* **XMA2 Audio:** Route through `audout` + FFmpeg XMA2 with Majin's `xma-context` + `xma-multistream-skip` fixes and `renut_nx_ultimate_base`'s XMA frame cache.
* **Known Codebase Traps to Fix Upfront:**
  1. **CMake x86 Host Leak:** `prototype/CMakeLists.txt` currently checks `OR CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64"`, which erroneously injects `-march=x86-64-v3 -mavx2` during ARM64 cross-compilation from an x64 host. **Never copy that guard.**
  2. **Unguarded Win32 in `cutscene.cpp`:** `#include <windows.h>` and `GetAsyncKeyState(VK_TAB)`/`VK_MENU` have no `#if defined(_WIN32)` guards — strip or guard before reuse.
  3. **PC Texture Cache Limits (`majin_app.h`):** `4096 MB` soft / `8192 MB` hard will immediately OOM a Switch — rely on `renut_nx_ultimate_base`'s memory governor with a tight eviction budget (`~256–384 MB`).

---

## 6. Lean Switch Packaging & UX Target

* **SD Card Layout:** `sdmc:/switch/majistic-nx/`
  * `majistic-nx.nro`
  * `majin.toml` (user settings: handheld/docked resolution, `majin_draw_distance_scale`, DoF/Bloom toggles, language, button layout, 4-core toggle, FPS counter)
  * `game_root/` (extracted locally from the user's own Xbox 360 disc)
  * `shaders/` (locally built DKSH cache)
  * `saves/` + `save_backup/` (atomic crash-safe save rotation)
  * `logs/` (disabled in normal play; crash log written on fault)
* **Quick Menu (Button Combo, e.g. Hold `L+R+Minus` or `A+B+X+Y+L+R`):**
  * Resolution preset (Handheld / Docked)
  * Draw Distance (`0.5x` – `1.0x`)
  * Post-Effects (DoF Off/On, Bloom Off/On)
  * Text & Voice Language
  * Button Layout (Switch / Xbox)
  * FPS / Frametime Counter
  * Save Settings & Exit

---

## 7. Phased Validation Roadmap (High-Level)

> Detailed implementation tasks will be defined in the next planning phase.

1. **Gate 0 — CPU Feasibility Spike (Real Hardware):**
   * Bring up the **European / PAL (`0.0.0.3`)** `default.xex` on `renut_nx_ultimate_base` + the essential Majin XMA2 fixes (`empty_packet_recovery`, `xma_packet_nav`).
   * Measure **pure CPU frame time on real Switch hardware at stock clocks** (4-core forwarder + direct calls) before investing weeks into graphics polish.
   * **Go Criterion:** CPU frame time comfortably below **~15–18 ms** in gameplay areas, leaving ample margin for `deko3d` command submission and GPU execution inside `33.33 ms`.
2. **Phase 1 — Bring-Up & D3D Hook Binding:**
   * Identify Majin's XDK D3D device layout and bind `reNut` D3D hooks to Majin's function addresses.
   * Validate boot, title screen (`titledemo1.wmv` bypass), HID controls, crash-safe saves, and XMA2 audio.
3. **Phase 2 — Clean-Room DKSH Shaders & Vanilla Visual Parity:**
   * Wire clean-room extraction of the ~242–274 shaders (`static.pak`, `eff.pak`, `HexaEngineXbox.knl`) through `XenosRecomp` → `uam` DKSH (`deko3d_variant_cache.py`).
   * Validate vanilla `1024` shadows, `SSSM`, foliage alpha-test/dither, and 2D HUD/UI.
4. **Phase 3 — Stock-Clock 30 FPS Tuning & Packaging:**
   * Profile real gameplay on Switch hardware; eliminate busy-waits; apply hot-function optimizations, SDK+app LTO+PGO, default `draw_distance` + `SysKemumaki` cuts, minimal quick menu, and optional browser-based clean-room installer.

---

## 8. Reference Ecosystem & Credits

* **[Majistic Recomp](https://github.com/kelvynzucco/majistic-recomp)** — Upstream PC static recompilation, reverse-engineered HexaEngine hooks (`draw_distance`, `SysKemumaki`, `timing`), and XMA2 fixes.
* **[renut_nx_ultimate_base](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base)** & **[renut_nx_ultimate_installer](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_installer)** by ChanseyIsTheBest — Unified Horizon OS + `reNut`/`deko3d` base, 4-core forwarder layout, post-codegen passes, hot-function workflow, and installer architecture.
* **[reNut](https://github.com/masterspike52/reNut)** by masterspike52 — Direct3D-level Xenos renderer.
* **[ReXGlue SDK](https://github.com/rexglue/rexglue-sdk)** by Tom Clay (built on [Xenia](https://xenia.jp)) — Xbox 360 static recompiler and runtime.
* **[plume](https://github.com/renderbag/plume)**, **[deko3d](https://github.com/devkitPro/deko3d)**, **[uam](https://github.com/devkitPro/uam)**, **[devkitA64 / libnx](https://devkitpro.org)**, and **[XenosRecomp](https://github.com/hedge-dev/XenosRecomp)** — Graphics abstraction, Switch GPU API, shader compiler, toolchain, and Xenos shader translator.
* **Reference `reNut`/`deko3d` Switch Ports:** [`blur-nx`](https://github.com/ChanseyIsTheBest/blur-nx), [`sa2-nx`](https://github.com/ChanseyIsTheBest/sa2-nx), [`mgr-nx-deko`](https://github.com/tuancapoo/mgr-nx-deko), [`mk9-nx`](https://github.com/Thorhax/mk9-nx), [`asura-nx`](https://github.com/BanhMi93P/asura-nx), [`ds1-nx`](https://github.com/VasilkovND/ds1-nx), [`alice-nx`](https://github.com/adumah/alice-nx).
