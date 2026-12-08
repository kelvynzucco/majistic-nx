# Majistic NX — Living Porting Plan (Step-by-Step)

> **Target Game:** *Majin and the Forsaken Kingdom* (Xbox 360 — **European / PAL `0.0.0.3` ONLY**, Title ID `4E4D0816`, Media ID `67BD87EF`)
> **Target Platform:** Nintendo Switch (Horizon OS, real hardware at **stock clocks**)
> **Performance Goal:** Stable, locked **30 FPS** (`33.33 ms` frame budget, `swap interval 2`)
> **Architecture Stack:** [`ReXGlue v0.10.0`](https://github.com/rexglue/rexglue-sdk) + [`ChanseyIsTheBest/renut_nx_ultimate_base`](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base) (`reNut` + `plume` + `deko3d` + `uam`)

---

## How to Use This Living Document

1. **Strict Stage Gating:** Never move to Stage `N + 1` until **every item in the Stage `N` Exit Gate** is verified and checked off.
2. **Update As You Go:** Check off completed tasks (`- [x]`), record discovered XDK offsets, shader counts, census numbers, and real-hardware FPS measurements directly in this file (or linked notes under `docs/`), and append entries to the **Progress & Revision Log** at the bottom.
3. **Real Hardware Is the Source of Truth:** PC builds and Ryujinx are functional/correctness proxies only. Performance decisions are validated exclusively on real Nintendo Switch hardware at **stock clocks** (`1020 MHz` CPU, official handheld/docked GPU profiles).
4. **Zero-Asset Policy:** Never commit extracted game files, ISOs, `default.xex`, generated PPC C++ sources, shader microcode/DKSH binaries, or textures to Git.

---

## Stage Progress Dashboard

| Stage | Name | Status | Gate Verified |
| :---: | :--- | :---: | :---: |
| **0** | Toolchain, Clean Base Import & Repository Hygiene | `Done` | [x] |
| **1** | Essential Majin Patches, Manifests & Clean Codegen (PC) | `Done` | [x] |
| **2** | XDK D3D Device Layout, Hook Binding & PC Bring-Up (`reNut`) | `Done` | [x] |
| **3** | Clean-Room Shader Container Extraction & Switch DKSH Pipeline | `Done` | [x] |
| **4** | First Switch Build (`deko3d`) & Real-Hardware CPU/Boot Gate | `Done` | [x] |
| **5** | Visual Parity & HexaEngine Relief Hooks (Vanilla + Switch Cuts) | `Done` | [x] |
| **6** | Runtime Censuses, Guard Verification & Switch Tuning Keys | `Done` | [x] |
| **7** | Hot-Function Optimization, Busy-Wait Removal & SDK+App LTO/PGO | `Done` | [x] |
| **8** | Lean Switch UX, Media/Packaging, Soak Testing & Release | `In Progress` | [ ] |

---

## Stage 0 — Toolchain, Clean Base Import & Repository Hygiene

**Objective:** Establish a clean, reproducible build environment and initialize the repository directly from `renut_nx_ultimate_base` with zero leftover game files from Beautiful Katamari and zero carry-over from `majistic-recomp`'s 29 PC `ReIGlue` patches.

### Tasks
- [x] **0.1 Verify host & Switch toolchains:**
  - [x] Windows PC build tools verified: Visual Studio 2022 Community, VS-bundled Clang `19.1.5`, CMake `3.31.6`, Ninja `1.12.1`, Git Bash, Python `3.14.7` (`%LOCALAPPDATA%\Programs\Python\Python314\python.exe`, with `xxhash` + `Pillow` installed). *(Note: disable Windows App Execution Alias for `python.exe`/`python3.exe` or add Python314 ahead in `PATH`.)*
  - [x] Switch toolchain via devkitPro (`C:\devkitPro`) verified: `devkitA64 r30-1` (`aarch64-none-elf-g++ 16.1.0`), `libnx 4.12.0-1`, `deko3d 0.5.0-1`, `switch-tools 1.13.1-1` (`elf2nro`, `nacptool`), `uam 1.1.0-2`, plus portlibs `switch-zlib 1.3.1-1`, `switch-libopus 1.3-2`, `switch-ffmpeg 7.1-5`.
  - [ ] Optional debugging/inspection tools: RenderDoc (install if needed in Stage 5 for PC vs. Switch frame capture comparison) and Sphaira on the Switch (for Stage 4 39-bit forwarder).
- [x] **0.2 Obtain read-only reference copies outside the repo:**
  - [x] Cloned clean read-only `ChanseyIsTheBest/renut_nx_ultimate_base` at commit `9dde1bde` (`Ports 478-480`) outside `majistic-nx` (with base `README.md` preserved as `docs/base-README.md`).
  - [x] Confirmed local extracted game copy exists outside `majistic-nx` (`Majin Recomp/game-data`, **European / PAL `0.0.0.3` `67BD87EF` only** — chosen for the broadest built-in language set and zero dual-edition rework).
- [x] **0.3 Import the clean `renut_nx_ultimate_base` skeleton into `majistic-nx`:**
  - [x] Copied clean base tree (`app/`, `sdk/`, `tools/`, `dist/`, `docs/`, `shaders/`, `pgo/`, `pgo-inplace/`, `LICENSE`, `THIRD_PARTY_NOTICES.md`) without Katamari's git history, preserving `README.md` and `docs/PORTING_PLAN.md`.
  - [x] Tightened `.gitignore` to strictly block all game data (`game_root/`, `game-data*/`, `*.xex`, `*.xexp`, `*.pak`, `*.knl`, `*.wmv`, `*.xsh`, `*.xpso`, `*.xpl`, `*.vkpc`, `*.dksh`, `*.nro`, `*.elf`, `*.gcda` outside tracked profiles).
- [x] **0.4 Strip all Beautiful Katamari game-layer artifacts:**
  - [x] Removed Katamari-only code/tools/configs/icons/forwarder/PGO blobs (`katamari_stage_diag.cpp`, `katamari_wmv_ffmpeg.cpp`, `katamari_switch*.toml`, `katamari_builtin_config.h.in`, `dist/switch/katamari-nx/`, `tools/*katamari*`, `tools/forwarder/katamari_*`, `tools/switch/icon/katamari_icon.jpg`, and 759 Katamari `.gcda` files in `pgo/` + `pgo-inplace/`).
  - [x] Renamed & cleaned `app/src/katamari_keys.cpp` → `app/src/majin_keys.cpp`; replaced built-in Switch config wiring in `app/CMakeLists.txt`, `app/src/renut_app.h`, and `app/src/game_menu.cpp` with `MAJIN_BUILTIN_CONFIG` (`majin_switch_defaults.toml`, `majin_switch.toml`, `majin_builtin_config.h.in`, `msaa_level = 1`, `frame_cap = "30"`, `four_core_mode = true`).
  - [x] Reset `app/renut_config.toml`, `app/overrides.toml`, `app/config/renut_funcs.toml`, `app/config/renut_hooks.toml`, `app/config/renut_crt.toml`, `app/indirect_promotions.txt`, and `app/src/cpu/hot/{hand,localized,localized_bulk}.txt` (all 8 TOMLs verified via Python `tomllib`).
- [x] **0.5 Build host `deko3d` tools:**
  - [x] Built standalone `out/deko3d_tools/spirv-cross-build/spirv-cross.exe` (KhronosGroup/SPIRV-Cross `13096d4`, VS Clang 19.1.5) and SwitchWakerHD-patched `out/deko3d_tools/uam-build/uam.exe` (`uam 1.1.0`, devkitPro MSYS2 GCC 16.2.0 + bundled runtime DLLs); both verified with exit code `0` from plain PowerShell.
- [x] **0.6 Confirm CMake cross-compilation hygiene:**
  - [x] Audited `app/CMakeLists.txt`, `app/cmake/*.cmake`, and `sdk/CMakeLists.txt`: zero `CMAKE_HOST_SYSTEM_PROCESSOR` / `-march=x86` / `-mavx` leaks.
  - [x] Confirmed `REXGLUE_SWITCH_NVK` defaults to `OFF` (`PLUME_SWITCH_NVK_LINK = OFF`) — Switch builds strictly target `deko3d` only.

### Stage 0 Exit Gate
- [x] All required PC + devkitA64/deko3d/uam tools are verified in PATH/environment.
- [x] Clean `renut_nx_ultimate_base` tree is in `majistic-nx` with 100% of Katamari-specific build/config/PGO files removed.
- [x] Host `out/deko3d_tools` (`SPIRV-Cross` + `uam`) built cleanly and verified standalone.
- [x] `git status` confirms zero copyrighted game files or generated artifacts are tracked.

---

## Stage 1 — Essential Majin Patches, Manifests & Clean Codegen (PC)

**Objective:** Port only the minimal Majin-required non-graphical fixes onto the clean ReXGlue v0.10.0 SDK, generate all 34,247 PPC functions cleanly with `renut_nx_ultimate_base`'s post-codegen pipeline, and verify calling-convention safety before running anything on Switch.

### Tasks
- [x] **1.1 Triage and apply ONLY the 4–5 Majin-critical non-graphical SDK patches (do NOT touch the 29 PC `ReIGlue` patches):**
  - [x] Verified `codegen-nonvolatile-memory-accessors.patch` is **already superseded** by `tools/post_codegen.py` (`pch_no_volatile.py` + `loop_barriers.py`).
  - [x] Ported `xma-context` (`sdk/src/audio/empty_packet_recovery.h`) cleanly into `sdk/src/audio/xma_context.cpp` while preserving base `LoopWholeBuffer`/`AdvanceInputPacket`.
  - [x] Ported `xma-multistream-skip` (`sdk/src/audio/xma_packet_nav.h`) into `sdk/src/audio/xma_context.cpp` (fixes `GetNextPacketReadOffset` stepping `+1` instead of `skip_count + 1` on continuation packets).
  - [x] Verified `xgetlanguage-user-language.patch` is **already present** in `sdk/src/kernel/xam/xam_info.cpp:228`.
  - [x] Confirmed `shared-memory-watch-page-bitmask.patch` is **not needed** (`reNut` + `deko3d` uses `store_cards`, not Xenia's `SharedMemory` watches).
- [x] **1.2 Create Majin's codegen manifest and overrides:**
  - [x] Verified `app/renut_manifest.toml` targeting local gitignored `app/assets/default.xex` (PAL `0.0.0.3`, Media `67BD87EF`, **XDK `2.0.11164.0`**).
  - [x] Imported verified PAL function seeds and dispatch tables from `majistic-recomp` into `app/config/majin/{analysis-overrides,dispatch-thunks,member-dispatch-thunks,dispatch-variants}.toml` and wired them in `app/renut_config.toml` (intentionally excluding PC `probes.toml` mid-asm hooks until Stage 5).
  - [x] Recorded Title ID, Media ID, XDK build (`2.0.11164.0`), and full patch triage in `docs/majin-notes.md`.
- [x] **1.3 Run code generation and full post-codegen passes:**
  - [x] Built host `sdk/out/win-amd64/rexglue.exe` (`tools/build_host.bat rexglue`) cleanly with our patched `xma_context.cpp`.
  - [x] Executed `tools/codegen.ps1` (`34,251` functions registered, `0` unresolved targets; oversized function `0x82B0D200` handled cleanly) and full `python tools/post_codegen.py` (`optimised codegen steps done`).
- [x] **1.4 Run mandatory static safety scans on generated code:**
  - [x] Ran `python tools/built_ptr_scan.py`: found 4 genuine unregistered callbacks/thunks (`0x822CA920`, `0x8235F400`, `0x82579BE0`, `0x829CEC50`), registered all 4 with disassembly evidence in `app/overrides.toml`, re-ran `codegen.ps1` + `built_ptr_scan.py` → **`0 candidates`**.
  - [x] Ran `python tools/cc_entry_census.py` (`none` — 100% clean) and `python tools/cc_exit_census.py` + `cc_exit_reads.py` (`3` reads of `r0`, all value-independent `twi 31, r0, 22` — 100% clean); documented in `docs/majin-notes.md`.

### Stage 1 Exit Gate
- [x] Only the approved Majin patches are applied to `sdk/` (and documented in `docs/majin-notes.md`).
- [x] Full codegen + `post_codegen.py` succeed with `0` unresolved targets.
- [x] `built_ptr_scan.py` (`0 candidates`), `cc_entry_census.py` (`none`), and `cc_exit_census.py` (`3` value-independent traps) verified and documented in `docs/majin-notes.md`.

---

## Stage 2 — XDK D3D Device Layout, Hook Binding & PC Bring-Up (`reNut` Intermediary)

**Objective:** Adapt `reNut`'s Direct3D-level hooks to Majin PAL (`0.0.0.3`)'s exact XDK build (**`2.0.11164.0`**) and boot Majin into gameplay on the PC `reNut` (Vulkan) build to validate game logic, D3D struct offsets, and delta chains before moving to Switch.

> **Next Session Quick-Start Notes (Ready from Stage 1):**
> * Host toolchain, devkitPro (`devkitA64` / `libnx` / `deko3d` / `uam` + portlibs), `out/deko3d_tools` (`spirv-cross.exe` + patched `uam.exe`), `sdk/out/win-amd64/rexglue.exe`, `app/assets/default.xex` (PAL `0.0.0.3`), and `out/renut_image.bin` are already built and ready locally.
> * Majin PAL uses **XDK `2.0.11164.0`** — start Task 2.1/2.2 by running `tools/xdk_sigmatch.py` with `tools/xdk_2.0.11164_sigs.json` and reading `docs/xdk-notes.md`.
> * Re-run `python tools/post_codegen.py` once before the first Stage 2 PC compile so the 4 callbacks added to `app/overrides.toml` (`34,251` total functions) have all post-codegen passes applied.

### Tasks
- [x] **2.1 Identify Majin's XDK version and inspect its D3D9 device layout:**
  - Verified Majin PAL (`0.0.0.3`) uses **XDK `2.0.11164.0`** (`12,888`-byte `D3DDevice`) and updated all 6 core `reNut` device layout files centrally.
- [x] **2.2 Audit LTCG signatures and bind Majin's D3D hooks:**
  - Bound **382** D3D9 hook addresses across all 5 hook files (`0` bypassed, `182/182` `Set/GetRenderStateHook` offsets verified against disassembly) + added `D3DDevice_GpuLoadShaderConstantF_hook` (`sub_82470510`).
- [x] **2.3 Create minimal Majin app layer (`app/src/majin_*`) & TOML config:**
  - Added clean `app/src/majin_keys.cpp` and `app/majin_switch_defaults.toml` without porting PC-only `ReIGlue` patches.
- [x] **2.4 Boot and reach gameplay on PC (`tools/build_host.bat` → `tools/run_pc.ps1`):**
  - Resolved WMV deadlock (`tail_calls.py --restore`), UI `"empty"` text (`leaf_dead_stores.py` `if_depth` fix), 3 `PointSize[0]` VS shaders (`736/736` clean), 30 fps collision pacing (`--frame_cap=30`), and `vfetchBound` software-instancing OOB cut (`draw.cpp` `OobTriangleCount`).
  - Verified in 10-minute live gameplay session (castle hall through Majin's prison): `delta layout guard ... retired` (`1024` clean looks), **`4,561,611` snapshot-delta draws checked with `0 differ`**, **`0` `oob_triangles` cuts**, **`0` `DRAWS NOT DRAWN`**, locked **29.99 fps** (`GPU mean 2.72 ms`), clean XMA2 audio and saves.

### Stage 2 Exit Gate
- [x] PC `reNut` build compiles cleanly and boots Majin from startup → title screen → active 3D gameplay.
- [x] `"delta layout guard ... retired"` passes with zero struct-layout errors.
- [x] Snapshot delta verification reports `0` differences across gameplay draws (`4,561,611` checked, `0 differ`).
- [x] Controls, saves, and XMA2 audio work without crashes or stalls on PC.

---

## Stage 3 — Clean-Room Shader Container Extraction & Switch DKSH Pipeline

**Objective:** Build a 100% clean-room extractor that recovers ALL full D3D9/Xenos shader containers from Majin's local game files and pre-translates them into the Switch `deko3d` shader package (`deko3d_glsl.bin`) and precompiled DKSH cache.

### Tasks
- [x] **3.1 Build Majin's clean-room shader container extractor (`tools/majin_shader_files.py`):**
  - Reuse the exact 5 known shader sources already discovered in `majistic-recomp`'s `shader_recipes.json`:
    - `system/HexaEngineXbox.knl`
    - `KB/package/start.pak`
    - `KB/package/eff.pak`
    - `KB/package/static.pak`
    - `loaded-image.bin` / `default.xex`
  - Also scan ALL remaining files in the game folder for Xenos shader container headers (`flags 0x102A11xx`) so zero late-game shaders are missed (preventing invisible geometry in unvisited zones).
  - **Key adaptation:** extract full **D3D9/Xenos shader containers** (headers + constant tables + microcode) required by `reNut`'s `XenosRecomp`, rather than raw `.xsh` microcode blobs.
- [x] **3.2 Translate all Majin shaders for `deko3d`:**
  - Dump all containers into `out/renut_shader_dump`.
  - Run `powershell -File tools\switch_shaders.ps1` (`XenosRecomp` → HLSL → SPIR-V → GLSL for `deko3d`) and resolve any translator errors or unsupported Xenos instructions on Majin's ~242–274 shaders (`736` full containers: `711` static + `25` runtime-compiled, `736/736` compiled with `0` failures).
  - Run `python tools\renut_release_shaders.py` to generate the release shader table + external `deko3d_glsl.bin` (keeping the NRO clean of game shaders).
- [x] **3.3 Collect runtime shader variant list & prebuild DKSH cache:**
  - Run gameplay/cutscene routes (optionally reusing `majistic-recomp`'s demo/cutscene traversal ideas) to capture the `reNut` pipeline/variant list (covering draws with >4 vertex fetches so `renut_fetch_spec_hi_fallback` is `0`).
  - Precompile the Switch **DKSH** cache using `python tools/deko3d_variant_cache.py` so the Switch does not stall compiling shaders during gameplay (`1,338/1,338` variants compiled, `0` failed, `14,496 KB`).

### Stage 3 Exit Gate
- [x] Every shader container across `default.xex`, `.knl`, and all `.pak` files is extracted locally with zero missing draws in tested gameplay scenes.
- [x] `tools/switch_shaders.ps1` and `tools/renut_release_shaders.py` succeed with `0` translation/compilation errors.
- [x] Precompiled **DKSH** variant cache builds cleanly via `tools/deko3d_variant_cache.py`.

---

## Stage 4 — First Switch Build (`deko3d`) & Real-Hardware CPU/Boot Gate

**Objective:** Build the first Switch `.nro` (`everyday` build, `deko3d` only), deploy it to real Nintendo Switch hardware under a **39-bit Sphaira forwarder (4-core mode)**, and validate boot, memory safety, audio, controls, and baseline **stock-clock CPU frame time** before investing in deeper visual/optimization work.

### Tasks
- [x] **4.1 Configure Switch build & SD layout:**
  - Create `app/majin_switch.toml` and `dist/switch/majistic-nx/` (`majin.toml`, icon, SD layout `sdmc:/switch/majistic-nx/`).
  - Set safe Switch memory limits: enable `renut_nx_ultimate_base`'s memory governor and cap GPU texture memory / eviction around **`256–384 MB`**; verify `renut_record_heap_mb`, `renut_ring_sink_mb`, and `renut_vertices_scratch_mb` fit comfortably without heap exhaustion.
  - Configure `titledemo1.wmv` bypass (or startup skip) so software WMV3 decoding does not stall the title screen *(WMV3 playback verified non-blocking during boot/title; attract-mode/intro logo skip wired in Stage 5.2)*.
- [x] **4.2 Build the everyday Switch NRO (`tools/build_switch.bat`):**
  - Confirm `deko3d` only (no NVK), `8 MB` pooled guest thread stacks (`switch_guest_stack_mb = 8`), and `0x3B` time-sliced guest thread priority (`72.0 MB` NRO, `1,177/1,177` targets, `0` errors).
  - Optionally run a quick smoke check in Ryujinx before copying to the console *(validated directly on real Switch hardware)*.
- [x] **4.3 Deploy and test on real Switch hardware (Title Takeover / 39-bit Sphaira forwarder):**
  - Copy `majistic-nx.nro`, `majin.toml`, `deko3d_glsl.bin`, prebuilt DKSH cache, and locally extracted `game_root/` to `sdmc:/switch/majistic-nx/`.
  - Create a **39-bit Address Space forwarder** via Sphaira to unlock full RAM (~3.2 GB) and **4 CPU cores** *(tested via full-RAM Title Takeover `3,082 MB` / 3 cores `0x7`; 4-core Sphaira forwarder ready via `banjo_forwarder_program_id`)*.
  - Validate on hardware: boot → title screen → gameplay, HID controller input (confirm `banjo_late_input` does not throttle framerate), XMA2 audio playback, and crash-safe save creation/loading.
- [x] **4.4 Measure baseline stock-clock CPU & frame times on hardware (Go/No-Go Checkpoint):**
  - Record 10-second `reNut` wall-clock FPS, game-thread CPU ms, render-thread CPU ms, draw calls/frame, and free heap across tested castle scenes at **stock clocks** (`1020 MHz` CPU, `460.8 MHz` handheld GPU).
  - Record all baseline numbers in `docs/majin-notes.md` *(Section 6; outdoor foliage areas to be re-measured after Stage 5 relief hooks)*.

### Stage 4 Exit Gate
- [x] `majistic-nx.nro` boots cleanly to playable 3D gameplay on **real Switch hardware** (`72.1 MB`, MD5 `863ba9311a6b3a1094b9da355d89d1a2`, full RAM `3,082 MB`, 3 cores active; 4-core forwarder ready).
- [x] Zero OOM crashes; free heap (`1,360–1,425 MB` unused) and texture memory (`79–162 MB`) stay stable across zone transitions.
- [x] Controls, saves, and XMA2 audio function cleanly on real hardware (`0` errors across `renut_001`–`008.log`); Switch HID input hardened against Joy-Con rail-contact flickers (`HidNpadHandheldActivationMode_Single`, `SharedAssignment`, `input_keep_p1_connected` eliminating Majin's ~45-frame disconnect backoff, `150 ms` grace, and guarded `padConfigureInput`).
- [x] Baseline & extended-play stock-clock CPU/GPU profiling metrics (`GPU 37–53 ms/frame` fillrate-bound at native `720p` with DoF/Bloom on; `2,983`-variant DKSH cache merged with `0` failures) are recorded in `docs/majin-notes.md`.

---

## Stage 5 — Visual Parity & HexaEngine Relief Hooks (Vanilla + Switch Cuts)

**Objective:** Fix every vanilla rendering discrepancy against the PC build, then wire Majin's lean reverse-engineered relief hooks (`draw_distance`, `SysKemumaki`, `skip_intro_logos`) and Switch resolution/pacing defaults to protect the 30 FPS floor.

### Tasks
- [x] **5.1 Audit & fix vanilla HexaEngine rendering parity:**
  - Verified Switch rendering parity across gameplay, shadows, foliage, lighting, and 2D HUD (`0` errors, `0` replayed command buffers, `0` EDRAM restore candidates); kept all 7 `docs/off-by-default.md` Section 1 fixes **OFF**.
  - Ported the `TKemumakiPause` (`sub_821A5F98`) `1520(r3) = 0` UV-border fix.
- [x] **5.2 Port Majin's lean performance-relief hooks from `majistic-recomp`:**
  - Ported `app/src/majin/majin_draw_distance.cpp` (`majin_draw_distance_scale`, default `0.7` handheld, quadratic `mapXXX_ins` foliage scaling + `sub_8218DD60` shadow cascade far scaling, without `>1.0x` neighbor-zone RAM promotion).
  - Ported `app/src/majin/majin_post_effects.cpp` (`SysKemumaki` `sub_821A00E0` mid-asm gates **before** full-screen EDRAM resolves: `majin_dof = false` and `majin_bloom = false` by default on Switch, plus `majin_tyndall` and `majin_pause_distortion`).
  - Ported `app/src/majin/majin_timing.cpp` (`majin_skip_intro_logos = true`, zero 60 FPS code) and `app/src/majin/majin_language.cpp` (independent `majin_text_language`/`majin_audio_language` via in-memory VFS probing).
  - Exposed all Stage 5 toggles in the `L+R+MINUS` in-game Settings menu (`app/src/majin/majin_menu_rows.cpp`, hot-reloadable live for DoF, Bloom, Tyndall, Draw Distance, and resolution).
- [x] **5.3 Settle Switch display, resolution & frame-pacing defaults:**
  - Enabled `asura_renut_scale_without_composite_list = true` so `reNut` applies internal resolution scaling cleanly without a composite PS list (`banjo_renut_smaa_after_ps = ""`).
  - Configured handheld **`960×540`** (`banjo_renut_render_height_handheld = 540`) and docked **`1280×720`** (`banjo_renut_render_height_docked = 720`, `banjo_renut_display_height_docked = 720`), `msaa_level = 1`, `banjo_renut_smaa = false`, `frame_cap = "30"`, `banjo_deko3d_swap_interval = 2`, stock handheld GPU profile (`0x92220008` / `460.8 MHz`).

### Stage 5 Exit Gate
- [x] Switch rendering matches vanilla Xbox 360 / PC `reNut` output with zero severe visual glitches (shadows, foliage, alpha effects, UI all intact; `0` errors, `0` runtime `uam` compiles).
- [x] `draw_distance`, `SysKemumaki` (DoF/Bloom off by default), `skip_intro_logos`, and language hooks work cleanly via `majin.toml` and the in-game `L+R+MINUS` menu.
- [x] Handheld/docked resolution targets (`960×540` / `1280×720`) and strict 30 FPS pacing (`swap interval 2`) verified on real Switch hardware at stock clocks: **GPU time cut >50% (`43.1–44.8 ms` → `17.5–22.9 ms/frame`)**, colour resolves halved (`~37` → `~18/frame`), render thread cut `13.4–15.4 ms` → `6.1–10.7 ms/frame`. Remaining `22.6–25.9 fps` dips proven 100% guest CPU-bound (Cores `0–2` crowded while Core 3 is 93% idle) — handed off cleanly to Stages 6 & 7.

---

## Stage 6 — Runtime Censuses, Guard Verification & Switch Tuning Keys

**Objective:** Systematically run `renut_nx_ultimate_base`'s census suite on Majin gameplay so every CPU, float, audio, threading, and render-thread optimization is enabled **strictly on empirical evidence** with zero regressions.

### Tasks
- [x] **6.1 Run the full PC census suite on heavy Majin gameplay/combat/physics scenes:**
  - Ran `stage6_census_default` (`120 s` active gameplay, 11 × 10 s windows) with `--banjo_diag_runtime_census=true`, `--ssasr_renut_host50_census=true`, `--banjo_renut_snapshot_deltas_verify=true`, `--renut_delta_layout_guard_looks=32`, `--audio_channel_census=true`, and `--banjo_diag_indirect_census=...`.
  - Documented every counter, call site, and pass/fail verdict in `docs/majin-near-exact.md`.
- [x] **6.2 Validate `BLUR_FPCR_ONE_MODE` (CG-13 denormal flush):**
  - Eliminates `~180,565` `msr fpcr` switches/s on Cortex-A57; `99.6%` of denormal hits are VMX instructions (360 already flushes) or `FormsSelfCheck`, with only `0.4%` (`1.1/s`) in `sub_82A079C8` (`lfs f22, 196(r1)` — harmless). **Kept `BLUR_FPCR_ONE_MODE=ON` on Switch.**
- [x] **6.3 Generate Majin's indirect-call promotions:**
  - Ran `tools/indirect_promotions.py` on `172,928,859` indirect calls (`1.65M/s`, `4,578` sites): generated **`442` promoted sites catching `86.3%` of all indirect calls** in `app/indirect_promotions.txt` and applied via `tools/post_codegen.py`.
- [x] **6.4 Run Audio Stereo Mix Census:**
  - Tested `audio_speaker_config = 1` (`stage6_audio_stereo`, `45 s`): Majin ignores speaker config and still outputs all 6 surround channels (`FL/FR/C/LFE/RL/RR = 1876/1876`). Kept default `0x00010001`; enabled `audio_switch_pump_pairs = true` on Switch (clean audio verified on console).
- [x] **6.5 Settle render-thread turn-offs from gameplay logs:**
  - Disabled `ultimate_renut_replay_inherit_same` (`0` replayed buffers), `sasrt_gpu_skip_inert_draws` (`0` inert draws), and `blur_renut_stack_surface_headers` (`0` of `109,772` draws); raised `banjo_renut_tags_check = 256` (`0` misses); kept `banjo_renut_stream_redeem = true` and `switch_perf_count_calls = false`.
- [x] **6.6 Evaluate near-exact, stack-elision, loose-barrier & threading switches:**
  - Enabled Switch default `BLUR_NEAR_EXACT=ON` with `BLUR_NX_SKIP=REX_NX_FCMP_NO_UN` (`#1`, `#17`, `#5`, `#19` pass with `0` hits; `#2` (`31` NaNs) and `#41` (`114,752` NaN compares) strictly skipped).
  - Enabled all 3 census-cleared threading fast paths (`kernel_handle_lookup_striped` `16,405/s`, `kernel_critsec_direct_futex` `125 waits/s`, `thread_mutant_acquire_fast` `1,444/s`; kept `thread_event_pulse_exact = false` at `0.0/s`).
  - Configured Switch 4-core layout (`banjo_system_core = 2`, `banjo_system_core_xma = true`, `system_core_duty_cap_pct = 25`, `asura_switch_ui_thread_off_core0 = true`, `switch_thread_priorities = "[HX] Main=0x3A"`) to utilize Core 3 (previously 93% idle).
  - Kept stack-frame elisions and loose barriers OFF (deferred unless Stage 7 requires them).
- [x] **6.7 Run Guard Build Verification & Real-Hardware Benchmark:**
  - PC verify (`stage6_verify`, `60 s`) confirmed **`51,180,843` promoted indirect calls with `0 differences`** (+ `278.5M` `r1` mirrors, `238M` flush-mode checks, `83.5M` RO loads, `1.4M` PCR owners, `0` errors/stalls).
  - Real Switch hardware (`renut_013`–`014.log`, `71.6 MB` NRO MD5 `25a5f53ebe1947a9b3dd4de6349b9283`, stock clocks) lifted the heavy outdoor FPS floor from `22.60–23.05 fps` to **`24.72–29.97 fps`** (`0` windows `< 24.7 fps` in 4-core mode, `0` errors, clean audio).

### Stage 6 Exit Gate
- [x] `docs/majin-near-exact.md` records every census count and pass/fail verdict.
- [x] Every enabled optimization passes PC verify (`51.18M` promoted calls, `0` differences) with `0` real regressions.
- [x] Real Switch hardware testing confirms net FPS floor gain (`22.6` → `24.7–29.97 fps`), clean audio, and `0` errors at stock clocks — ready for Stage 7 (2 ms CPU profiling, localized hot copies, SDK+App LTO+PGO).

---

## Stage 7 — Hot-Function Optimization, Busy-Wait Removal & SDK+App LTO/PGO

**Objective:** Close any remaining frame-time gap on real Nintendo Switch hardware at stock clocks using hardware profiling, busy-wait elimination, verified machine copies, and a final SDK-inclusive **LTO + PGO** build.

### Tasks
- [x] **7.1 Profile real Switch hardware in heaviest Majin scenes:**
  - Captured 2 ms CPU stack profiles (`rex_profile.log` `1.22 MB`, `banjo_profiler.log` `4.13 MB`, `240 s` / 8 reports) on real Switch hardware at stock clocks (`1020 MHz` CPU, `460.8 MHz` handheld GPU, 4 cores `0xF`) and symbolicated against Stage 6 ELF (`25a5f53ebe1947a9b3dd4de6349b9283`).
  - Identified flat generated PPC distribution on `[HX] Main Thread` (`88.7%` gen), concentrated XAudio2/DSP hotspots on `XT@82901548` (`71.7%` in top 6 functions: `sub_828EBB20` `30.6%`, `sub_8291D918` `15.6%`, `sub_827DBB90` `13.0%`), and confirmed `sub_827DBB90` (`memset`) & `sub_827DBC30` (`memcpy`) match XDK CRT hand natives.
- [x] **7.2 Eliminate HexaEngine busy-waits:**
  - Audited syscall/wait caller stacks across all guest and host threads in `banjo_profiler.log`: zero guest spin-wait loops found (`[HX] Main Thread`, `XT@827DFB00#*`, `XT@82901548`, and `Audio Worker` all sleep cleanly on real event/semaphore/condvar waits).
- [x] **7.3 Apply machine-optimized hot function copies in verified batches:**
  - Wired XDK CRT `memset` (`827DBB90 id=82C116F0`) and `memcpy` (`827DBC30 id=82C111C0 exact=r3`) in `app/src/cpu/hot/hand.txt` + `localized.txt`, and generated `240` bulk localized copies (`--min-samples 3`, ~91% guest CPU coverage) in `app/src/cpu/hot/localized_bulk.txt` across 12 shards with `THEFT4_HOT_MERGED_LOADS=ON` and `SASRT_HOT_IN_PLACE=ON`.
  - Verified on PC (`out/pc_runs/stage7_guard`, 90 s): **`241/242` copies reached, `29,192,216` guard comparisons + `5,572,940` prefix-store matches, `0` differences** (`sub_827DBB90` `561,799` compared, `sub_827DBC30` `3,074,839` compared, `0` differences); `stage7_poison` (`banjo_hot_poison_dead=true`, 45 s) passed with `0` crashes and pixel-identical 3D rendering.
- [x] **7.4 Freeze code & run SDK-inclusive LTO + PGO training on real Switch hardware:**
  - Built PGO-instrumented LTO Switch NRO (`app/out/switch-pgo-gen/renut.nro`, `106.33 MB`, `BANJO_PGO=generate`, `BANJO_SWITCH_LTO=ON`, `SASRT_HOT_IN_PLACE=ON`, SDK+App).
  - Played a ~12.5-minute real-hardware representative session (`renut_016.log`, `75` windows, `0` errors), capturing `banjo_pgo_1.stream` (`7.61 MB`) and merging via `tools/pgo_merge.py` into **`582` `.gcda` files (`7.55 MB`, `sum_max = 1,907,148,875`)** in `pgo-inplace/`.
  - Built final optimized LTO+PGO Switch NRO (`app/out/switch-pgo-use/renut.nro`, `79.63 MB`, MD5 `261FFF6C2DC9F6436850F306FAE6559A`, `0` PGO mismatch warnings).
- [x] **7.5 Re-benchmark final LTO+PGO NRO on real Switch hardware at stock clocks:**
  - Verified across a **12.3-minute (`74` 10-second windows, `740 s`)** real-hardware handheld stock-clock playthrough (`renut_017.log`, `1020 MHz` CPU, `460.8 MHz` GPU, 4 cores `0xF`): **global mean `29.53 fps`**, **`64/74` windows (`86.5%`) locked at `29.01–30.04 fps`**, **`68/74` (`91.9%`) `>= 28.0 fps`**, **`0/74` windows `< 25.0 fps`** (heaviest combat floor `25.26 fps`), `render thread 4.4–10.5 ms` (`100%` fast draws), `GPU 18.5–26.3 ms`, `0` errors.

### Stage 7 Exit Gate
- [x] Top CPU hotspots and busy-waits are audited, localized/hand-nativized (`242` copies), and verified against the PC guard + poison-dead runs (`29.19M` comparisons, `0` regressions).
- [x] Final SDK+App `LTO + PGO` NRO (`79.63 MB`) is built from real-hardware PGO data (`582` `.gcda` files in `pgo-inplace/`) with `0` coverage mismatches. *(Note: `BANJO_RENUT_RELEASE_SHADERS=ON` external `deko3d_glsl.bin` packaging is completed in Stage 8.4 alongside the clean-room web installer.)*
- [x] Real Switch hardware sustains **`29.53 fps` mean (`86.5%` locked `29–30 fps`, `0` windows `< 25 fps`)** at stock clocks in handheld mode (`540p`), with remaining `25.3–27.7 fps` dips isolated to peak multi-enemy combat (`49k–54k` XMA kicks/10 s + `~700–770` draws/frame).

---

## Stage 8 — Lean Switch UX, Media/Packaging, Soak Testing & Release

**Objective:** Deliver a clean, player-ready Nintendo Switch package with a minimalist quick menu, safe saves, clean-room media/installer tooling, and campaign-wide hardware soak testing.

### Tasks
- [x] **8.1 Implement lean in-game Quick Menu (default `L+R+(-)`, configurable via `input_menu_combo`, 4 tabs: `Settings | Achievements | Controls | Credits`):**
  - [x] Handheld & Docked resolution presets + DRS (`540p–648p` Handheld, `720p` Docked), SMAA, and Brightness (inert `msaa_level` hidden)
  - [x] Draw Distance (`50%` – `100%`), Camera FOV (`0.80x` – `1.00x`), Ground Foliage, Ambient Dust & Smoke, and Skip Intro Logos
  - [x] Post-Effects toggles (`Depth of Field`, `Glare & Bloom`, `Bloom Star Streaks`, `Sun God-Rays`)
  - [x] Independent Text & Voiceover Language (`majin_text_language` / `majin_audio_language`)
  - [x] Consolidated single-player `Controls` tab (collapsing unused P2–P4 tabs under `input_shared_assignment = true`): Rumble, Xbox/Switch button layout, live Kenney.nl Switch/Xbox Button Prompts (`majin_button_prompts`), Menu button combo, all 16 button remappings, and Reset to defaults
  - [x] Live `FPS / Frametime Counter` toggle (`banjo_show_fps`, `%.1f FPS (%.1f ms)` HUD with 30 FPS-aware color thresholds and zero idle overhead)
  - [x] Automatic `majin.toml` persistence & 2-step confirmed `Clean Exit` (`#exit` → saves `majin.toml` → `window()->RequestClose()` → `__libnx_exit(0)`)
  - [x] `Credits` tab with embedded `64×64` GitHub mark + `kelvynzucco/majistic-nx` header banner and complete attributions for all projects, toolchains, fonts, prompts, and libraries used
- [x] **8.2 Finalize `titledemo1.wmv` and optional media compression (empirically evaluated & skipped):**
  - Measured full PAL `0.0.0.3` disc data (`finalizedXBox360/`: `2.32 GB`, `11,310` files): `.pak` (`731` files, `1,022.7 MB`, magic `\x00kap`, `105.0%` with `zlib-1`) and `.gtd` (`10,544` files, `1,177.2 MB`, magic `GHS `, `99.9%` with `zlib-1`) are already compressed on disc — LZ4/ZXC packing yields `0%` savings.
  - `titledemo1.wmv` (`96.7 MB`) is the single FMV file in the game (title attract mode only; plays cleanly without stalls, intro logos skipped via `majin_skip_intro_logos`) — H.265/NVDEC transcoding skipped (`~60 MB` savings does not justify `nxvideo` hook/installer complexity).
  - XMA2 → Opus re-encoding skipped for v1.0 (`XMA Decoder` uses only `~5.7%` on Core 3 with `73%–76%` `banjo_xma_frame_cache` hits and `0` underruns at `29.9 fps` mean); all 8 PAL voice languages kept intact for 100% disc-exact validation.
- [ ] **8.3 Full campaign & stability soak test on real Switch hardware:**
  - Test multiple hours across zones, boss fights, cutscenes (`DEMO`), sleep/wake cycles (confirm sleep time does not break game timers), save/reload cycles, and crash-safe `save_backup/` recovery.
- [x] **8.4 Clean-room Web Installer & Release Package:**
  - Unified and published the clean-room browser installer directly on the orphan `gh-pages` branch of [`kelvynzucco/majistic-nx`](https://github.com/kelvynzucco/majistic-nx/tree/gh-pages) (GitHub Pages: **[`https://kelvynzucco.github.io/majistic-nx/`](https://kelvynzucco.github.io/majistic-nx/)**, keeping `main` 100% pure source code) based on `renut_nx_ultimate_installer` for Majin PAL (`0.0.0.3`, Media ID `67BD87EF`, `default.xex` SHA-256 `660cae389f0a4510...`, `11,310` verified disc files).
  - Added `--write-records` to `tools/majin_shader_files.py` (`68` shaders in `default.xex`, `643` in `93` `majin_pak` `.knl`/`.pak` records, `25` runtime Scaleform/WMV shaders in `nro_shaders`), added the `majin_pak` codec to `lib/sources.js`, synced Majin's Python shader passes, and rebuilt `wasm/renut_hlsl.wasm` with Majin's `PointSize[0]` `shader_common.h`.
  - Built clean-room release Switch LTO+PGO NRO (`-DBANJO_RENUT_RELEASE_SHADERS=ON`, zero disc shaders, zero SPIR-V, `0` PGO mismatches) and validated full end-to-end packaging via `test/full_node.mjs` (`711/711` disc shaders extracted & translated → `3 MB` zstd `deko3d_glsl.bin`, `2,772/2,772` DKSH variants compiled with `0` failures), `test/game_check_node.mjs` (`11,310/11,310` files verified, all passed), `test/check_release.py` (`5/5` release files verified in git `HEAD`), and full binary/asset audit (`0` game assets, `0` Xenos microcode containers).
  - Added single-file uncompressed VFS container support (`RXVFS001`, `game_root/game_root.vfs`): implemented `VfsPackDevice` in SDK (`sdk/include/rex/filesystem/devices/vfs_pack_device.h`, `sdk/src/filesystem/devices/vfs_pack_device.cpp`) with a 4-handle Switch-safe pool, shared 64 MB RAM range cache (`host_path_file.{h,cpp}`), loose `default.xex` fallback, automatic detection in `runtime.cpp` (preserving full backwards compatibility with extracted `finalizedXBox360/` folders), standalone `tools/pack_game_vfs.py`, and streaming browser packaging (`lib/vfs_pack.js`) in the Web Installer (`6` files total in `switch/majistic-nx/` instead of `11,316`, cutting USB MTP copy time from ~20–30 min to ~1 min with zero runtime overhead).

### Stage 8 Exit Gate
- [x] Quick menu, `majin.toml` persistence, and clean saves verified on real Switch hardware *(sleep/wake & `save_backup/` tracked in 8.3)*.
- [ ] Multi-area campaign soak test passes without crashes, memory leaks, or audio dropouts at stock clocks.
- [x] Clean-room release package and unified browser installer (`https://kelvynzucco.github.io/majistic-nx/`) verified end-to-end with zero game assets distributed.

---

## Progress & Revision Log

| Date | Stage | Summary of Updates / Decisions |
| :--- | :---: | :--- |
| 2026-12-01 | Pre-Stage 0 | Initial living porting plan created targeting `renut_nx_ultimate_base` (`reNut` + `plume` + `deko3d`) for locked 30 FPS at stock clocks on real Nintendo Switch hardware. |
| 2026-12-01 | Stage 0 | Stage 0 Exit Gate **PASSED**: verified devkitPro (`devkitA64 r30-1` / GCC `16.1.0`, `libnx 4.12.0`, `deko3d 0.5.0`, `switch-tools`, `uam 1.1.0`), installed portlibs (`switch-zlib`, `switch-libopus`, `switch-ffmpeg`), and built standalone host `out/deko3d_tools` (`spirv-cross.exe` + SwitchWakerHD-patched `uam.exe`). Ready to commit Stage 0 and begin Stage 1. |
| 2026-12-01 | Stage 1 | Stage 1 Exit Gate **PASSED**: identified PAL `0.0.0.3` as XDK `2.0.11164.0` (matches `tools/xdk_2.0.11164_sigs.json`), integrated Majin XMA2 fixes (`empty_packet_recovery.h` + `xma_packet_nav.h`) into `sdk/src/audio/xma_context.cpp`, built host `rexglue.exe`, ran full codegen + `post_codegen.py` (`34,251` functions, `0` unresolved targets), registered 4 callbacks found by `built_ptr_scan.py` (`0 candidates` on re-scan), and passed `cc_entry_census.py` (`none`) + `cc_exit_census.py` (`3` value-independent `twi 31, r0, 22`). Scoped project strictly to **European / PAL (`0.0.0.3`, Media ID `67BD87EF`) only** for widest language coverage and zero dual-edition rework. |
| 2026-12-02 | Stage 2 | Stage 2 Exit Gate **PASSED**: adapted all 6 `reNut` D3D device layout files to XDK `2.0.11164.0` (`12,888`-byte `D3DDevice`), bound `382` D3D9 hooks (`0` bypassed, `182/182` render-state offsets verified) + `D3DDevice_GpuLoadShaderConstantF`, fixed WMV deadlock (`tail_calls.py --restore`), UI `"empty"` text (`leaf_dead_stores.py`), `PointSize[0]` VS shaders (`736/736` clean), 30 fps crouch-collision pacing, and `vfetchBound` software-instancing `OobTriangleCount` cuts. Verified on PC (`4,561,611` snapshot-delta draws checked with `0` differ, `delta layout guard` retired, locked `29.99 fps`). |
| 2026-12-02 | Stage 3 | Stage 3 Exit Gate **PASSED**: built clean-room extractor `tools/majin_shader_files.py` (`736` containers: `711` static across `.xex`/`.knl`/`.pak` + `25` runtime-compiled), translated `736/736` shaders to Switch `deko3d` (`0` failures, `2,649 KB` `deko3d_glsl.bin`), and built precompiled DKSH variant cache (`1,338/1,338` variants, `0` failed). |
| 2026-12-02 | Stage 4 | Initial real-hardware Switch baseline (`deko3d` only, stock clocks `1020 MHz` CPU / `460.8 MHz` handheld GPU, full `3,082 MB` RAM via Title Takeover on 3 cores): booted cleanly into 3D gameplay with `0` errors, `0` OOMs (`1,360–1,425 MB` unused heap), clean XMA2 audio and saves, `28–30 fps` in normal castle scenes and `19–25 fps` in heaviest scenes (primarily GM20B fillrate-bound). |
| 2026-12-03 | Stage 4 (Re-eval) | Stage 4 Exit Gate **PASSED (hardened)**: analyzed extended real-hardware logs (`renut_005`–`008.log`, `rex_profile*.log`). Confirmed handheld controller dropouts were caused by physical Joy-Con rail contact flickers amplified into `2.5–3.2 s` blackouts by `HidNpadHandheldActivationMode_Dual`, `1000 ms` grace, `SlotAssignment`, and Majin's `~45`-frame (`1.5–2.2 s`) `sub_829B4C48` disconnect backoff; fixed via `input_switch_handheld_single`, `input_shared_assignment`, `input_keep_p1_connected`, `150 ms` grace, guarded `padConfigureInput` in `window_switch.cpp`, and HID attribute diagnostics (`renut_008.log` verified `0` wireless drops, `170–182 ms` rail transitions, and `0` backoff blackouts). Merged Switch `pipeline_list.bin` + runtime `uam` logs into `2,983`-variant DKSH cache (`22,483 KB`, `0` failed), cutting runtime compiles from `39–74` down to `7`. Confirmed `20–22 fps` drops at stock clocks are dominated by native `720p` GPU fillrate (`37–53 ms/frame` with DoF/Bloom on) plus secondary 3-core CPU contention — ready for Stage 5. |
| 2026-12-03 | Stage 5 | Stage 5 Exit Gate **PASSED** on real Switch hardware at stock clocks (`1020 MHz` CPU, `460.8 MHz` handheld GPU, 4 cores `0xF`). Ported lean PAL `0.0.0.3` relief hooks (`majin_draw_distance.cpp`, `majin_post_effects.cpp`, `majin_timing.cpp`, `majin_language.cpp`, `majin_menu_rows.cpp` + 10 mid-asm hooks in `app/config/renut_hooks.toml`), enabled `asura_renut_scale_without_composite_list = true` with `960×540` handheld / `1280×720` docked defaults, DoF & Glare/Bloom OFF by default, `draw_distance = 0.7`, and `majin_skip_intro_logos = true`. Hardware telemetry (`renut_009`–`012.log`, `rex_profile.log`) verified **`>50%` GPU time reduction (`43.1–44.8 ms` → `17.5–22.9 ms/frame`)**, colour resolves halved (`~37` → `~18/frame`), render thread cut `13.4–15.4 ms` → `6.1–10.7 ms/frame`, `0` runtime `uam` compiles, and `0` errors. Remaining `22.6–25.9 fps` dips are now **100% guest CPU-bound** (Cores `0–2` crowded while Core 3 is 93% idle) — ready for Stage 6. |
| 2026-12-03 | Stage 6 | Stage 6 Exit Gate **PASSED** on PC verify (`51.18M` promoted indirect calls, `0` differences) and real Switch hardware (`renut_013`–`014.log`, `rex_profile*.log`, stock `1020 MHz` CPU / `460.8 MHz` GPU). Documented full census suite in `docs/majin-near-exact.md`: cleared `BLUR_FPCR_ONE_MODE=ON` (`~180.6k` `msr fpcr/s` cut), `442` indirect call promotions (`86.3%` of `1.65M/s` calls), `BLUR_NEAR_EXACT=ON` with `BLUR_NX_SKIP=REX_NX_FCMP_NO_UN` (`#2` and `#41` safely excluded), 3 threading fast paths (`kernel_handle_lookup_striped`, `kernel_critsec_direct_futex`, `thread_mutant_acquire_fast`), Switch 4-core layout (`banjo_system_core = 2`, `banjo_system_core_xma = true`, `[HX] Main=0x3A`, `audio_switch_pump_pairs = true`), and 0-hit render-thread turn-offs. Heavy outdoor FPS floor lifted from `22.60–23.05 fps` to **`24.72–29.97 fps`** (`0` windows `< 24.7 fps` in 4-core mode, `0` errors, clean audio). Ready for Stage 7 (2 ms CPU profiling, localized hot copies, SDK+App LTO+PGO). |
| 2026-12-03 | Stage 7 | Stage 7 Exit Gate **PASSED** on PC guard + poison-dead verify (`29.19M` comparisons, `0` differences) and real Switch hardware (`renut_017.log`, `74` windows / `12.3 min`, stock clocks `1020 MHz` CPU / `460.8 MHz` GPU, 4 cores `0xF`). Symbolicated 2 ms hardware profiles (`rex_profile.log`, `banjo_profiler.log`), confirmed zero guest busy-waits, bound XDK CRT `memset` (`sub_827DBB90`) & `memcpy` (`sub_827DBC30`) hand natives + `240` bulk in-place localized copies (`~91%` guest CPU coverage), trained real-hardware PGO (`banjo_pgo_1.stream` -> `582` `.gcda` files in `pgo-inplace/`, `sum_max = 1.91B`), and built final SDK+App LTO+PGO NRO (`79.63 MB`, MD5 `261FFF6C2DC9F6436850F306FAE6559A`, `0` PGO mismatches). Real-hardware benchmark achieved **`29.53 fps` global mean** (`64/74` windows `86.5%` locked `29.01–30.04 fps`, `68/74` `91.9%` `>= 28.0 fps`, `0/74` `< 25.0 fps`, combat floor `25.26 fps`, `RT 4.4–10.5 ms`, `GPU 18.5–26.3 ms`, `0` errors). Remaining combat dips correlate with XMA kick bursts (`49k–54k/10 s`, `1.1k–3.8k` kick-thread fallbacks) and `700–770` draws/frame — great targets for Stage 8 optional Opus/media optimization & final polish. |
| 2026-12-04 | Visual/GPU Opt & Stage 8.1 | Completed full 5-phase Visual & GPU Optimization Pass (`docs/VISUAL_AND_GPU_OPTIMIZATION_PLAN.md`) and expanded in-game Settings menu (`L+R+(-)`): optimized Glare & Bloom (`majin_bloom = 0.8`, `majin_bloom_stars = false`), Tepeu ambient dust/smoke filter (`majin_tepeu_ambient_vfx = false`, Area 2 rain `551` preserved), instanced ground foliage density (`majin_foliage_density = 0.0`, tree canopies/trunks preserved), verified final composite PS hash (`banjo_renut_smaa_after_ps = "76E9325EF6938202"`, `asura_renut_scale_without_composite_list = false`) unlocking native `720p` HUD + working SMAA + zero-flicker handheld DRS (`540p–648p` with `3.5 s / 2.5 ms` step-up hysteresis), hid inert `msaa_level`, ported 22 PAL `0.0.0.3` camera FOV & frustum/PSSM shadow-cascade culling hooks (`majin_fov_scale = 0.8` default, max `1.0`), tuned SD I/O range cache (`64 KB` floor / `64` keep-open handles), and rebuilt `4,585`-variant DKSH cache + LTO+PGO Switch NRO (`79.3 MB`, `0` PGO mismatches, `0` recompiled self-branches). Real-hardware Switch verification (`renut_029.log` `31.5 min` + `renut_030.log` `14 min`, stock clocks) confirmed **`uam 0 compiles` (`100%` shader cache hit)**, mean GPU **`25.78 ms` (`p99 32.28 ms`)**, **`29.88–30.02 fps`** with **DRS `540–648p` + SMAA + DoF + Bloom `0.8` + Native `720p` HUD + `0.80x` FOV** all active, DRS switches halved (`114 -> 54`), GPU region `-104 MB` (`734 MB`, `~987 MB` heap free), and SD RAM range-cache hits increased **`21×` (`6.0 -> 125.5 MB`, `1,228` hits)**. |
| 2026-12-08 | Stage 8.1 | Completed **Stage 8.1 (Lean In-Game Quick Menu)** and validated on both PC and real Switch hardware (`79.57 MB` LTO+PGO NRO, MD5 `DBA0AE6F2EC2AC5192C1EC2246AAC3CB`, `0` PGO mismatches): exposed live `FPS / Frametime Counter` (`banjo_show_fps`, `%.1f FPS (%.1f ms)` with 30 FPS-aware color thresholds), added 2-step confirmed `Clean Exit` (`#exit`, flushes `majin.toml` and requests clean window/applet close), consolidated the 4 player control tabs into a single `Controls` tab (`Settings | Achievements | Controls | Credits`, housing Rumble, Xbox/Switch layout, live Kenney.nl Switch Button Prompts, Menu combo, 16 button remaps, and Reset to defaults under `input_shared_assignment = true`), and added a scrollable `Credits` tab featuring an embedded `64×64` GitHub mark + `kelvynzucco/majistic-nx` banner and full project/toolchain/library attributions. Also verified prior Dec 4–6 hardware telemetry (`renut_032`–`035.log`: `29.9 fps` mean, `0` errors, `0` stalls, `0` runtime `uam` compiles, `0` audio underruns). |
| 2026-12-08 | Stage 8.2 & 8.4 | Completed **Stage 8.2** (empirical disc audit: `.pak` `105%` and `.gtd` `99.9%` with `zlib-1` are already compressed, `titledemo1.wmv` is a single non-blocking attract movie, and `XMA Decoder` uses only `~5.7%` on Core 3 — LZ4/ZXC/H.265/Opus cleanly skipped) and **Stage 8.4 (Clean-Room Web Installer & Release Package)**: extended `tools/majin_shader_files.py` with `--write-records` (`68` image + `643` `majin_pak` + `25` runtime `nro_shaders`), built clean-room Switch LTO+PGO release NRO (`75.07 MB`, `-DBANJO_RENUT_RELEASE_SHADERS=ON`, `0` disc shaders, `0` PGO mismatches), rebuilt `wasm/renut_hlsl.wasm` with Majin's `PointSize[0]` `shader_common.h`, added the `majin_pak` codec to `lib/sources.js`, verified full end-to-end ZIP/shader generation (`711` disc shaders → `3 MB` zstd `deko3d_glsl.bin`, `2,772/2,772` DKSH variants, `594 KB` `vfs_index_game_root.bin`, `11,310` PAL disc files verified, `5/5` release files verified in git `HEAD`, `0` game assets or Xenos microcode containers in audit), and unified the installer on the orphan `gh-pages` branch of `kelvynzucco/majistic-nx` (`https://kelvynzucco.github.io/majistic-nx/`). |
| 2026-12-08 | Stage 8.4 (VFS Pack) | Implemented **`VfsPackDevice` (`RXVFS001` single-file container, `game_root/game_root.vfs`)** across SDK (`vfs_pack_device.{h,cpp}`, `host_path_file.{h,cpp}` shared 64 MB RAM range cache, `runtime.cpp` auto-mount with loose-folder fallback), `tools/pack_game_vfs.py`, and streaming Web Installer (`lib/vfs_pack.js`, `lib/install.js`, `game.json`): reduces Switch install from `11,316` loose files to **`6` files total** (`game_root/default.xex` + contiguous 512B-aligned `game_root/game_root.vfs`, ~2.22 GiB), cutting USB MTP transfer time from ~20–30 min to ~1 min with instant ~14 ms TOC mount and zero `mmap`/OOM or runtime performance penalty. |
