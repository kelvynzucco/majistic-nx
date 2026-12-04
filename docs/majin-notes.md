# Majistic NX — Game & Porting Notes (`Majin and the Forsaken Kingdom`)

> Living technical log recording executable metadata, SDK patch triage, code generation censuses, XDK/D3D findings, and real-hardware Switch benchmarks.

---

## 1. Target Executable & XDK Metadata

Supported edition: **European / PAL (`0.0.0.3`, Media ID `67BD87EF`) ONLY** — chosen because it includes the widest built-in language set and avoids dual-edition address/hook maintenance overhead.

| Field | Value (`tools/xex_info.py`) |
| :--- | :--- |
| **Title ID** | `4E4D0816` |
| **Media ID (PAL)** | `67BD87EF` (`version 0.0.0.3`, `disc 1/1`) |
| **Original PE Name** | `KB.exe` |
| **XDK Build Version** | **`2.0.11164.0`** (`D3D9`, `D3DX9`, `XGRAPHC`, `XAPILIB`, `XBOXKRNL`, `XONLINE`, `LIBCMT`, `XMP`, `XMCORE`); **`2.0.11164.3`** (`XAUDIO2`, `XAPOBA`, `XAPOFX`) |
| **Compiler / Linker** | `C1`/`C2` `16.0.10224.0`, `LINK` `10.0.10224.0` |
| **Load Address / Image Size** | `0x82000000` / `0x00E30000` (`default.xex` `12,234,752` bytes) |
| **Entry Point** | `0x8267C100` |
| **Imports** | `xam.xex` (`78` records), `xboxkrnl.exe` (`292` records), min kernel `2.0.8955.0` |
| **Reference XDK Signatures in Base** | `tools/xdk_2.0.11164_sigs.json` and `docs/xdk-notes.md` match Majin's exact XDK `2.0.11164` |

---

## 2. Stage 1.1 — SDK Patch Triage (Clean ReXGlue v0.10.0 Base)

None of the 29 `ReIGlue` / PC visual patches from `majistic-recomp` are ported. Only the 5 candidate Majin non-graphical patches were audited against `renut_nx_ultimate_base` (`9dde1bde`):

| # | Candidate Patch (`majistic-recomp`) | Verdict in `majistic-nx` | Notes |
| :-: | :--- | :---: | :--- |
| 1 | `codegen-nonvolatile-memory-accessors.patch` | **Already Superseded** | `tools/post_codegen.py` already runs `tools/pch_no_volatile.py` + `tools/loop_barriers.py` (safer on GCC AArch64). |
| 2 | `xma-context.patch` + `empty_packet_recovery.h` | **Ported** | Integrated into `sdk/src/audio/xma_context.cpp` + `sdk/src/audio/empty_packet_recovery.h` while keeping base `LoopWholeBuffer`/`AdvanceInputPacket`. |
| 3 | `xma-multistream-skip.patch` + `xma_packet_nav.h` | **Ported** | Integrated into `sdk/src/audio/xma_context.cpp` + `sdk/src/audio/xma_packet_nav.h`; fixes `GetNextPacketReadOffset` stepping `+1` instead of `skip_count + 1` on continuation packets (`packet_frame_offset >= kBitsPerPacket`). |
| 4 | `xgetlanguage-user-language.patch` | **Already Present** | `sdk/src/kernel/xam/xam_info.cpp:228` already reads `user_language` and Switch system language (`"System"`). |
| 5 | `shared-memory-watch-page-bitmask.patch` | **Not Needed** | `reNut` + `deko3d` uses `store_cards`, not Xenia's `SharedMemory` watch buckets. |

---

## 3. Code Generation & Static Safety Scans (Stage 1)

### 3.1 Code Generation (`tools/codegen.ps1` + `tools/post_codegen.py`)
* **Registered functions:** **`34,251`** (`23,306` `.pdata` functions, `0` unresolved branch targets).
* **Generated files:** `341` written (warning only for oversized function `0x82B0D200` at `1,356,937` bytes exceeding `max_file_size_bytes`, handled cleanly without error).
* **Overrides imported from `majistic-recomp` (PAL `0.0.0.3`):** `app/config/majin/{analysis-overrides,dispatch-thunks,member-dispatch-thunks,dispatch-variants}.toml`. *(PC mid-asm hooks in `probes.toml` were intentionally excluded; only Switch-relevant relief hooks will be ported in Stage 5.)*
* **Key `post_codegen.py` optimization highlights (167 recompilation TUs):**
  * `pch_no_volatile`: `16` guest memory macros made non-volatile, paired with `21,759` loop barriers (`10,238` marked `REX_LOOP_BARRIER_W`).
  * `direct`: `104,182` direct calls rewritten.
  * `guest_cas` / `guest_fences`: `654` CAS sites, `9` `sync`, `146` `lwsync`, `14` `eieio`.
  * `flush_mode_flow`: `11,801` flush-mode checks proven by control flow (`8,682` kept).
  * `vec_byteswap`: `11,625` 16-byte reversals + `1,987` shuffle tables; `109` `vsel` → NEON; `77` 128-byte `dcbz` → `DC ZVA`.
  * `ro_constants`: `7,901` float, `1,269` double, `268` int, `121` vector loads folded from read-only data (`0x82000600`–`0x82119B3C`).
  * `float_loads` & `single_floats`: `45,700` single-precision loads; `9,130` `fadds`, `7,015` `fsubs`, `23,253` `fmuls`, `1,548` `fdivs`, `1,528` `fsqrts` promoted to single-precision float.
  * `loop_locals` & `leaf_locals`: `9,238` call-free loop regions (`59,700` registers promoted to locals) + `692` leaf functions (`6,435` registers promoted).
  * `r1_preserve`: `32,928` of `34,068` functions proven to preserve `r1`; `inline_leaves`: `6,533` tiny leaf functions; `tail_calls`: `1,785` guaranteed tail calls.

### 3.2 `tools/built_ptr_scan.py` (Callback Discovery)
* **Initial scan:** found **4 real unregistered callbacks/thunks** built in code via `lis + addi/ori` (disassembled from `out/renut_image.bin` and registered in `app/overrides.toml`):
  * `0x822CA920` (`size = 12`): `lwz r11,84(r3); stw r11,0(r4); blr` (built at `0x82A57D68`)
  * `0x8235F400` (`size = 12`): `lis r11,0x82BD0000; addi r3,r11,26344; blr` (built at `0x82A78BF0`)
  * `0x82579BE0` (`size = 4`): `b 0x82579A00` tail-call thunk (built at `0x82565960`, `0x825659CC`)
  * `0x829CEC50` (`size = 4`): `blr` no-op callback (built at 21 sites `0x829D0EEC`..`0x829D1B84`)
* **Verification scan after registration:** **`0 candidates`** (`34,251` functions registered).

### 3.3 Calling Convention Safety (`cc_entry_census.py` & `cc_exit_census.py`)
* **`cc_entry_census.py`:** `pointer-reached functions reading v0 or v32-v63 on entry (must be none): none` — **PASS (100% clean)**.
* **`cc_exit_census.py` / `cc_exit_reads.py`:** `3` reads of `r0` across `19,549` indirect call sites (`824D1FE0@74`, `824FD998@422`, `824FD998@484`), **all 3 are `twi 31, r0, 22`** (unconditional trap, 100% value-independent) — **PASS (100% clean)**.
* **Verdict:** Full register-liveness assumptions (`SASRT_REG_LIVENESS_EXIT_ABI=1`, `SASRT_REG_LIVENESS_HOOKS_ABI=1`) are safe to keep enabled for Majin's machine copies in Stage 7.

---

## 4. Stage 2 — XDK `2.0.11164.0` D3D Layout, Hook Binding & PC Bring-Up (`reNut`)

### 4.1 Device Layout & Hook Binding
* **Device struct & offsets (`XDK 2.0.11164.0`):** Updated all 6 core layout files (`d3d.h`, `device_state.h`, `d3d/hooks/state.cpp`, `d3d/hooks/draw.cpp`, `d3d/hooks/surfaces.cpp`, `d3d/hooks/resources.cpp`) to match Majin's exact `12,888`-byte `D3DDevice` layout.
* **Hook bindings:** Bound **382** D3D9 hook addresses across all 5 hook files (`tools/hook_bypass_check.py`: **0 bypassed**). Cross-checked all **182 `Set/GetRenderStateHook` bindings** against Majin's generated disassembly (**0 offset mismatches**).
* **`D3DDevice_GpuLoadShaderConstantF` (`sub_82470510`):** Added hook in `app/src/renut_engine/gpu/d3d/hooks/state.cpp` to mirror PM4 direct constant uploads (`sub_823C45C0`) into `m_Constants` and re-mark dirty groups in `m_Pending[0/1]`, resolving the `+6049` (`PixelShaderF[2].x`) snapshot delta mismatch.
* **Minimal app layer:** Added `app/src/majin_keys.cpp` and `app/majin_switch_defaults.toml` (`banjo_late_input` kept compatible with Majin's input thread).

### 4.2 Root-Cause Fixes Discovered During PC Bring-Up
1. **WMV `titledemo1.wmv` deadlock (`tools/tail_calls.py` + `tools/post_codegen.py`):** Added `--restore` to `tools/tail_calls.py` and wired it first in `tools/post_codegen.py` so re-running post-codegen preserves clean tail-call restoration; WMV playback verified clean.
2. **All UI text `"empty"` & missing controller icons (`tools/leaf_dead_stores.py:292-370`):** Fixed multiline `if (...) { ... }` `if_depth` tracking so dead-store pruning does not drop stores inside multiline conditional blocks. Re-ran `tools/post_codegen.py` + rebuilt; subtitles, menus, and button prompts render crisply.
3. **3 `PointSize[0]` VS shaders failing DXC (`shader_common.h` + `vertex_format.cpp`):** Mapped `PointSize[0]` (`PSIZE0`) to SPIR-V vertex input location `29` (`082CE02618E4A56B`, `17D7C9B07DB55639`, `E4195CE25D12A9E4`), achieving **736/736 (100%)** clean shader compilations and **`0` `DRAWS NOT DRAWN`**.
4. **Crouch-passage invisible wall above 30 fps:** Majin's collision push-out (`sub_822A9550`) assumes native 30 fps root-motion steps; locking `--frame_cap=30` resolves crouch movement through narrow passages cleanly.
5. **Missing instanced castle pillars, capitals, walls, bridges & roofs (`app/src/renut_engine/gpu/render/draw.cpp:17040-17049`):** Majin uses Xenos `vfetchBound` software instancing (`local_vertex = index % verts_per_instance`, `instance_id = trunc(index / verts_per_instance)`), duplicating index buffers `10×`–`27×` with vertex indices intentionally `>= stream0_vertex_count`. `OobTriangleCount` (`ssasr_oob_triangles`) was treating instances `1..N-1` as out-of-bounds stream-0 reads and cutting every instanced draw down to instance `0` (`>20M` triangles dropped every 10 s). Fixed `OobTriangleCount` to skip cutting when the vertex shader uses `DrawSummaryOf(*vs).bound_fetches` or `vs->entry->vertexFetchMemoryMask`.

### 4.3 Stage 2 Exit Verification (Interactive PC Gameplay — 10 min, Castle through Majin's Prison)
* **Log:** `out/pc_runs/gameplay2/gameplay2.log` (17:01–17:11 session, `2,809` log lines) + screenshots `app/out/pc/capturas/captura_035..039.png`.
* **Delta layout guard:** `delta layout guard: 1024 clean looks (60323 marked groups, 13459 changed, every change marked): retired for this run` — **PASS**.
* **Snapshot delta verification (`--banjo_renut_snapshot_deltas_verify=true`):** **`4,561,611` draws checked, `0 differ`** — **PASS**.
* **Rendering completeness:** **`0` `oob_triangles` cuts**, **`0` `DRAWS NOT DRAWN`**, **`0` errors/criticals**; full castle architecture, Majin's prison, menus, subtitles, and HUD verified visually — **PASS**.
* **Frame pacing (`--frame_cap=30`):** locked **`29.99 fps`** (`mean 33.34 ms`, render thread mean `2.36 ms`, GPU mean `2.72 ms`) — **PASS**.
* **CPU generated-code self-checks (`[verify]`):** `2,819,205,990` flush-mode flow checks (`0` switches), `780,487,095` RO constant folds + `10,023,574` PCR checks (`0 differ`), `2,956,265,522` `r1` mirror checks (`0 differ`), `20,167,855` stack forwards (`0 differ`) — **PASS**.
* **Audio, controls & saves:** XMA2 frame cache `4,147` frames answered (`61.1%` hit), `2,637` decoded, `0` errors; controls and save/reload verified across sessions — **PASS**.

---

## 5. Stage 3 — Clean-Room Shader Extraction & Switch `deko3d` DKSH Pipeline

### 5.1 Clean-Room Shader Container Extractor (`tools/majin_shader_files.py`)
* **Archive format (`.knl` `\x00lnk` / `.pak` `\x00kap`):** Big-endian `0x80`-byte header, followed at `0x80` by `u32 tbl_sz (= count * 0x120)` and `u32 count`, then `count` TOC entries of `0x120` bytes (`+0x110`: `comp_sz, uncomp_sz, is_comp, reserved`), followed at `0x88 + tbl_sz` by packed entries. Compressed entries begin with `u32 nblocks` (`0` = uncompressed framed payload `u32 payload_len` + data; `>0` = `nblocks` records of `u32 blk_sz, u32 z_sz, zlib_data` advancing by `4 + blk_sz`).
* **Full-disc verification (`--scan-all`):** Walked all **`732`** `.knl`/`.pak` archives under `finalizedXBox360/` (`9,345/9,345` compressed entries decompressed with exact byte-length match) plus `out/renut_image.bin` and runtime `D3DXCompileShader` captures (`app/out/pc/shader_capture`):
  * `out/renut_image.bin` (`default.xex`): **`68`** containers
  * `KB/package/eff.pak`: **`151`** containers (`+151` unique)
  * `KB/package/start.pak`: **`4`** containers (`+4` unique)
  * `KB/package/static.pak`: **`449`** containers (`+448` unique)
  * `system/HexaEngineXbox.knl`: **`41`** containers (`+40` unique)
  * **Total static containers across entire disc:** **`711`** (`0` additional shader containers in any of the other `728` `.knl`/`.pak` files).
  * **Runtime-compiled shaders (`D3DXCompileShader` from embedded HLSL strings in `default.xex`):** **`25`** (`22` Scaleform GFx UI shaders + `3` WMV/XMV & solid-color shaders).
  * **Grand total in `out/renut_shader_dump`:** **`736` shaders (`282` VS, `454` PS)**.
* **Gameplay coverage check (`app/out/pc/pipeline_list.bin`, RNPL v9):** `8,032` recorded pipelines (`82` unique VS, `126` unique PS), **`0` missing VS**, **`0` missing PS**, **`0` `renut_fetch_spec_hi_fallback`** events in `gameplay2.log`.

### 5.2 Switch `deko3d` Translation & Release Packaging
* **`tools/switch_shaders.ps1`:** Updated Python 3.14 auto-detection (checks `$env:LOCALAPPDATA\Programs\Python\Python314\python.exe`, `C:\Python314\python.exe`, and `PATH`) and ran end-to-end across all `736` shaders:
  * `XenosRecomp` (early-alpha pass + `renut_early_alpha.py` + `deko3d` SPIR-V pass): `2,521` branchless predicated blocks (`0` memory fetches in them), `378` bool specialization constants in `52` shaders, `0` failed `BANJO_HLSL_OVERRIDE` shaders, `67` pixel shaders with `kill`, `2` depth writers, `0` indexed literal arrays.
  * `tools/deko3d_shaders.py` (`spirv-cross` + `deko3d_glsl.py` + `uam`): **`736/736` compiled, `0` failed** (`vs`: `282` DKSH, median `7,424` B, max `272,384` B; `ps`: `454` DKSH, median `9,216` B, max `39,680` B).
  * `tools/deko3d_glsl_opt.py`: all `736` shaders optimized across all `62` `uam` GLSL passes into `out/deko3d_shaders/glsl_opt`.
  * `tools/deko3d_shader_package.py`: `736` shaders (`30 MB` GLSL) packed to **`2,649 KB`** (`128 KB` zstd dictionary) at `app/out/renut_switch/deko3d_glsl.bin`.
  * `tools/renut_switch_shader_cache.py`: generated `app/out/renut_switch/shader_cache_switch.cpp` (`228 KB` source + `1,985 KB` SPIR-V), verified `736/736` exact hash match against `shader_cache_deko3d.cpp`.
* **`tools/renut_release_shaders.py`:** Succeeded with **`0` errors**, generating SPIR-V-stripped `app/out/renut_switch_release/shader_cache_switch.cpp` and external `app/out/renut_switch_release/sd/deko3d_glsl.bin` (`2,649 KB`, `736` shaders).

### 5.3 Precompiled DKSH Variant Cache (`tools/deko3d_variant_cache.py`)
* Built from `app/out/pc/pipeline_list.bin` (RNPL v9, includes `fetch_types_hi` for >4 vertex fetches) + `--generic` (every shader's generic fallback variant so no draw stalls on first compile, especially the `272 KB` vertex ubershader):
  * `11,698` expanded pipelines (`+528` generic variants not in the list) -> **`1,338` unique stage variants** (`0` stages without GLSL).
  * **`1,338/1,338` variants compiled (`0` failed)** -> **`14,496 KB`** (`out/deko3d_shaders/deko3d_shaders.bin`).
  * Exported and key-verified `out/deko3d_shaders/deko3d_variants_prepare.txt` (`1,338` variants) for optional `s4ep2_prepare_shaders_list` preloading on Switch.

---

## 6. Stage 4 — First Switch Build (`deko3d`) & Real-Hardware Stock-Clock Baseline

### 6.1 Build Configuration & SD Deployment
* **Everyday Switch NRO (`tools/build_switch.bat`):** Built `app/out/switch/renut.nro` (`72.0 MB`, MD5 `2446ff8ceba44c2c49ba0f020190cddc`, `1,177/1,177` Ninja targets, `0` errors) using devkitA64 GCC `16.1.0`.
* **Key flags verified in `CMakeCache.txt`:** `REXGLUE_SWITCH_NVK=OFF` (`deko3d` only), `MAJIN_BUILTIN_CONFIG=ON` (`app/majin_switch_defaults.toml` + `app/majin_switch.toml` compiled in), `BANJO_SWITCH_EARLY_RA=OFF` (`-mearly-ra=none`), `BLUR_FPCR_ONE_MODE=ON`, `BANJO_REGISTER_O0=ON`, `SASRT_HOT_GUARD_FORMS=OFF`, `SASRT_HOT_IN_PLACE=ON`.
* **Packager (`tools/package_switch.ps1`):** Generated `COPY_TO_SD_switch_majistic-nx/` with `majistic-nx.nro`, `majin.toml`, `deko3d_glsl.bin` (`2.6 MB`), `deko3d_shaders.bin` (`14.2 MB`), and `configs/{majin_play,majin_profile}.toml`.

### 6.2 Real-Hardware Validation (Stock Clocks: CPU `1020 MHz`, Handheld GPU `460.8 MHz`, EMC `1331.2 MHz`)
* **Test environment:** Real Nintendo Switch hardware launched via Title Takeover (`01007EF00011E000`, full **`3,082 MB`** heap, **3 CPU cores** `0x7` — not yet using a 4-core Sphaira forwarder NPDM, so 4-core mode will add another full core of headroom).
* **Stability & correctness across 4 live hardware runs (`renut_001.log`–`renut_004.log`, `5,136` log lines total, ~15 min playable gameplay through the castle):**
  * **`0` errors, `0` criticals, `0` `DRAWS NOT DRAWN`, `0` OOM crashes** — user reported **"100% playable"**.
  * **Audio (XMA2):** `1,876` contexts decoded in `23.1 ms` per 10 s (`max 0.11 ms`), `0` kick-thread fallbacks; `XMA Decoder` `6.3–7.0%` CPU + `Audio Worker` `1.4–1.5%` CPU.
  * **Memory safety (`banjo_renut_memory_policy` + `sasrt_memory_governor`):**
    * Heap: `1,325–1,353 MB` taken of `3,082 MB` (**`1,360–1,425 MB` never handed out**).
    * GPU region: `332–368 MB` (`45–46` blocks, peak `366 MB`), `8` render targets (`18 MB` at 1x `720p`), `194–397` textures (`79–114 MB`, including `30–38` resolve targets `45–50 MB`), `memexport` `8 MB`.
    * Guest memory: `436–484 MB` committed (`0.0` emulated/SEH page faults/s).
* **Baseline Stock-Clock Performance (Go/No-Go Checkpoint):**
  * **Normal castle gameplay (`renut_003.log`, `renut_004.log`):**
    * **FPS:** median **`29.49–29.52 fps`** (`26.04–30.19 fps`), frequently locked **`30.00 fps`** (`1% low 22.3–27.8 fps`).
    * **Render thread CPU:** median **`2.98–6.59 ms/frame`** (`max 7.88 ms`).
    * **GPU (`460.8 MHz` handheld):** median **`7.65–31.61 ms/frame`** (`28.7–31.6 ms` in 3D scenes, `178–292` draws/frame).
  * **Heaviest interior/mid-castle scenes (`renut_002.log`, `58` 10-second windows):**
    * **FPS:** median **`28.05 fps`**, min **`19.00 fps`** (`19.0–25.8 fps` during heaviest scenes).
    * **Render thread CPU:** median **`7.96 ms/frame`**, peak **`13.44 ms/frame`** (at `517` draws/frame).
    * **GPU (`460.8 MHz` handheld):** median **`33.38 ms/frame`**, peak **`52.62 ms/frame`** (`241–517` draws/frame).
  * **Per-thread CPU breakdown (`rex_profile.log` at `30.0–30.2 fps`):**
    * Total process CPU: **`155%–207%`** across 3 cores (`300%` capacity on 3 cores; `400%` on 4-core forwarder).
    * Hottest threads: `XT@82901548` (`46.4–49.6%`), `[HX] Main Thread` (`24.7–48.4%`), `XT@827DFB00` workers (`22.2–26.0%` + `7.8–18.1%`), `renut render` (`21.3–23.8%`), `uam compile` (`8.4–15.3%` during first-run misses), `XMA Decoder` (`6.3–7.0%`).
  * **Go/No-Go Verdict — CLEAR GO:** Stock-clock CPU (`1020 MHz`, even on 3 cores without PGO/LTO/hot copies) already sustains `30 fps` comfortably. The primary bottleneck on heavy scenes is **GM20B handheld GPU fillrate/passes (`39–53 ms/frame`)**, directly validating Stage 5's `SysKemumaki` (DoF + Glare/Bloom off) and `draw_distance` relief hooks plus Stage 6 GPU/DKSH optimizations.
* **Runtime shader cache update:** Merged `38` Switch runtime `uam` variants logged in `deko3d.log` into `out/deko3d_shaders/deko3d_shaders.bin` via `tools/deko3d_variant_cache.py --merge ... --runtime-log ...` -> **`1,376` variants (`14,744 KB`, `0` failed)** to eliminate runtime `uam` compiles on future runs.

### 6.3 Stage 4 Re-Evaluation (Extended Playthrough: `renut_005`–`renut_007.log`, `rex_profile*.log`)
* **Controller dropout / slow recovery root cause & fix:**
  * Extended handheld logs recorded **33 HID disconnects** (`SwitchInputDriver: pad 0 absent for 1000..1047 ms`, plus 3 on `pad 1`), triggered by rail contact flickers on attached Joy-Cons.
  * Each rail flicker cascaded into a **2.5–3.2 s** loss of input due to: (1) Horizon's default `HidNpadHandheldActivationMode_Dual` dropping both sides when one rail flickers, (2) `input_switch_disconnect_grace_ms = 1000` freezing stale state for 1 s, (3) Majin's `sub_829B4C48` entering a **~45-frame (`1.5–2.2 s`) polling backoff** whenever `XamInputGetState` returns `X_ERROR_DEVICE_NOT_CONNECTED`, (4) `SlotAssignment` stranding a split Joy-Con on Player 2, and (5) a redundant `padConfigureInput` call on the UI thread in `sdk/src/ui/window_switch.cpp`.
  * **Applied Stage 4 input fixes (stock clocks untouched):**
    * `sdk/src/ui/window_switch.cpp`: guard `padConfigureInput` in `ReadUiEntry` with `hidGetSupportedNpadStyleSet`.
    * `sdk/src/input/switch/switch_input_driver.cpp`: added `input_switch_handheld_single` (`HidNpadHandheldActivationMode_Single`), single-sweep grace termination when another slot connects in `EnumerateDevices`, and lightweight `style`/`attributes` (`IsLeftConnected`/`IsRightConnected`/`IsWired`) change logging.
    * `sdk/src/input/input_system.cpp`: added `input_shared_assignment` (`SharedAssignment` merging all connected pads into Player 1) and `input_keep_p1_connected` (returns neutral `X_ERROR_SUCCESS` during transient drops so Majin never enters its 45-frame backoff and reconnects within 1 frame).
    * `app/majin_switch_defaults.toml`: enabled `input_shared_assignment = true`, `input_keep_p1_connected = true`, `input_switch_handheld_single = true`, `input_switch_disconnect_grace_ms = 150`, `input_joycon_sideways = false`, `input_joycon_sideways_stick = false`.
* **Extended-play 20–22 FPS analysis (stock clocks: CPU `1020 MHz`, GPU `460.8 MHz`, 3 cores `0x7`):**
  * **Primary bottleneck (GPU fillrate/passes, `44/58` `<25 fps` windows in `renut_007`, `26/45` in `renut_006`):** `40.8–53.8 ms/frame` GPU at native `720p` with DoF + Glare/Bloom enabled and `draw_distance = 1.0` (directly targeted by Stage 5). Confirmed in `rex_profile.log` `#95–#98`: raising CPU to `1785 MHz` while GPU stayed at `460.8 MHz` left the scene GPU-bound at `40.9–48.9 ms` (`19.9–24.8 fps`).
  * **Secondary bottleneck (3-core CPU contention, `14/58` `<25 fps` windows in `renut_007`, `19/45` in `renut_006`):** `253%–296%` CPU across 3 cores (`[HX] Main Thread` up to `75.8%`, `XT@82901548` up to `61.1%`, plus background `uam compile` up to `67.6%` on cache misses) — targeted by updated DKSH cache below, 4-core Sphaira forwarder, and Stage 6/7 optimizations.
* **Updated DKSH cache & Stage 4 NRO:**
  * Merged Switch `pipeline_list.bin` (`9,880` pipelines) + `260` runtime `uam` variant log lines from `renut_001`–`007.log` -> **`2,983` variants (`22,483 KB`, `0` failed)** in `out/deko3d_shaders/deko3d_shaders.bin`.
  * Rebuilt `app/out/switch/renut.nro` (`72.1 MB`, MD5 `863ba9311a6b3a1094b9da355d89d1a2`, `0` errors).

---

## 7. Stage 5 — Visual Parity, HexaEngine Relief Hooks & Switch Resolution Scaling

### 7.1 Visual Parity Audit (`5.1`)
* Confirmed all 7 game-specific visual fixes in `docs/off-by-default.md` Section 1 remain **OFF** (`0` replayed command buffers, `0` EDRAM restore candidates, `0` copy-engine fringes).
* Ported the `TKemumakiPause` (`sub_821A5F98`) UV-shift fix (`1520(r3) = 0`) to prevent pause/map border melting when `majin_pause_distortion = true`.

### 7.2 Lean Majin Relief Hooks (`5.2`, PAL `0.0.0.3` ONLY — zero 60 FPS code)
* **Mid-asm hooks (`app/config/renut_hooks.toml` + `app/src/title_midasm_hooks.h`, 10 hooks total):**
  * `app/src/majin/majin_draw_distance.cpp`: `majin_draw_distance_scale` (`0.5–1.5`, hot-reload, Switch default `0.7`) via 6 mid-asm hooks (`0x8233E0F8`, `0x8233E108`, `0x8233E270`, `0x8233E2B4` in `sub_8233DE98`; `0x8218B8E4`, `0x8218B924` in `sub_8218B600`) with quadratic `mapXXX_ins` instanced vegetation scaling + shadow cascade far scaling (`sub_8218DD60`). Omitted `>1.0x` open-world neighbor-zone RAM promotion to keep Switch memory strictly bounded.
  * `app/src/majin/majin_post_effects.cpp`: `majin_dof` (default `false` on Switch), `majin_bloom` (default `false` on Switch), `majin_tyndall` (default `true`), `majin_pause_distortion` (default `true`) gating `SysKemumaki` (`sub_821A00E0`) **before** full-screen EDRAM resolves (`0x821A0578` `+0x448`, `0x821A05E4` `+0x3A4`, `0x821A066C` `+0x4C4`, `0x821A0B64` `+0x5A4`) plus direct pass safety guards (`sub_821A4028`, `sub_821A2C10`, `sub_821A26C8`, `sub_821A5F98`).
  * `app/src/majin/majin_timing.cpp`: `majin_skip_intro_logos` (default `true` on Switch) via `sub_821CEB68` + `sub_823D4B80` (zero 60 FPS code, zero `<windows.h>`).
  * `app/src/majin/majin_language.cpp`: independent `majin_text_language` and `majin_audio_language` via `sub_8216F170` + `sub_821AB0A0` using in-memory VFS asset probing (`REX_KERNEL_STATE()->file_system()->ResolvePath`).
  * `app/src/majin/majin_menu_rows.cpp`: registered all Stage 5 toggles in the `L+R+MINUS` in-game Settings menu via `blur::SetGameMenuRows` (live hot-reload for DoF, Bloom, Sun God-Rays, Draw Distance, and Handheld/Docked resolution).

### 7.3 Switch Display, Resolution & Pacing Defaults (`5.3`)
* Enabled `asura_renut_scale_without_composite_list = true` in `app/majin_switch_defaults.toml` so `reNut` applies internal resolution scaling cleanly with `banjo_renut_smaa_after_ps = ""`.
* Defaults: handheld **`960×540`** (`banjo_renut_render_height_handheld = 540`), docked **`1280×720`** (`banjo_renut_render_height_docked = 720`, `banjo_renut_display_height_docked = 720`), `frame_cap = "30"`, `banjo_deko3d_swap_interval = 2`, `msaa_level = 1`, `banjo_renut_smaa = false`, stock clocks (`1020 MHz` CPU, `460.8 MHz` handheld GPU profile `0x92220008`, `1331.2 MHz` EMC).

### 7.4 Real-Hardware Stage 5 Benchmark (`renut_009`–`012.log`, `rex_profile.log`)
* **Test environment:** Real Nintendo Switch hardware at **stock clocks** (`CPU 1020.0 MHz`, `GPU 460.8 MHz`, `EMC 1331.2 MHz`), **4 cores active (`mask 0xF`)**, `SoC 43.6 °C`, NRO `72.1 MB` (MD5 `826948cd4d31ec0285bbff7fd9bb59f5`).
* **Before (Stage 4 `renut_008.log`, `720p`, DoF/Bloom ON, `draw_distance = 1.0`) vs. After (Stage 5 `renut_009`–`012.log`, `540p`, DoF/Bloom OFF, `draw_distance = 0.5–0.7`):**
  * **GPU time:** **`43.08–44.78 ms/frame` → `17.47–22.93 ms/frame`** (**>50% GPU time cut**; `10–16 ms` headroom under the `33.33 ms` 30 FPS budget in every gameplay window!).
  * **Render thread CPU:** **`13.38–15.41 ms/frame` → `6.07–10.65 ms/frame`** (**~40% reduction**).
  * **Colour resolves:** **`~37/frame` → `~18/frame`** (**50% fewer full-screen resolves**).
  * **Runtime `uam` compiles:** **`0` compiles (`0 ms`, `1,165` DKSH cache hits)**; **`0` errors**, **`0` emulated/SEH page faults**.
  * **Intro logo skip:** Verified live (`[Majin Skip Logos] bypassed startup logo movie and fades (state 0 -> 4)`).
* **Bottleneck Shift Identified for Stages 6 & 7:**
  * Gameplay now locks at **`29.5–30.00 fps`** across most areas, with remaining dips to **`22.6–25.9 fps`** proven to be **100% guest CPU-bound** (in the slowest `22.60 fps` window, `GPU = 18.93 ms` and `render = 8.42 ms` with `0.0 ms` renderer waits).
  * Per-thread profile (`rex_profile.log`) reveals `CPU total 233–247%` (of `400%`) with all guest threads (`[HX] Main Thread` `73–79%`, `XT@82901548` `47–50%`, `XT@827DFB00` workers `28–35%` + `22–29%` + `12%` + `8%`, `XMA Decoder` `8%`) plus `renut render` (`20%` on Core 1) crowded onto Cores `0–2` (`mask 0x7`), while Core 3 (`mask 0x8`) is **93% idle** (`renut stage 4.1%` + `Audio Worker 2.5%`). Directly motivates **Stage 6** (censuses, thread/core placement, indirect promotions, stereo audio) and **Stage 7** (2 ms hardware sampling, localized hot copies, SDK+App LTO/PGO).

---

## 8. Stage 6 — Runtime Censuses, Indirect Promotions & Switch Threading Validation
* Full census methodology, counts, and per-switch pass/fail table documented in `docs/majin-near-exact.md`.
* **Applied & verified:**
  * `app/indirect_promotions.txt`: `442` promoted indirect call sites covering `86.3%` of Majin's `1.65M/s` indirect calls (`51,180,843` verified on PC with `0 differences`).
  * `app/CMakeLists.txt`: Switch default `BLUR_NEAR_EXACT=ON` with `BLUR_NX_SKIP=REX_NX_FCMP_NO_UN` (`#1`, `#17`, `#5`, `#19` enabled; `#2` and `#41` kept exact).
  * `app/majin_switch_defaults.toml`: `banjo_system_core = 2`, `banjo_system_core_xma = true`, `system_core_duty_cap_pct = 25`, `asura_switch_ui_thread_off_core0 = true`, `switch_thread_priorities = "[HX] Main=0x3A"`, `kernel_handle_lookup_striped = true`, `kernel_critsec_direct_futex = true`, `thread_mutant_acquire_fast = true`, `audio_switch_pump_pairs = true`, plus 0-hit render-thread turn-offs (`ultimate_renut_replay_inherit_same = false`, `sasrt_gpu_skip_inert_draws = false`, `blur_renut_stack_surface_headers = false`, `banjo_renut_tags_check = 256`).
* **Real-Hardware Switch Result (`renut_013`–`014.log`, NRO `71.6 MB`, MD5 `25a5f53ebe1947a9b3dd4de6349b9283`, stock clocks):**
  * Heavy outdoor FPS floor improved from `22.60–23.05 fps` (Stage 5) to **`24.72–29.97 fps`** (`0` windows `< 24.7 fps` in 4-core mode), `GPU 18.2–25.3 ms/frame`, `0` errors, `0` runtime `uam` compiles, clean audio (`471/471` buffers).
  * Ready for **Stage 7** (`banjo_cpu_profiler = true` 2 ms sampling -> localized hot copies -> SDK+App LTO + PGO) to close the final `~15–20%` single-thread guest CPU gap in `[HX] Main Thread` (`74–79.5%`).

---

## 9. Stage 7 — 2 ms Hardware Profiling, CRT Hand Natives, Bulk Localized Copies & SDK+App LTO+PGO
* **Real-hardware 2 ms CPU sampling (`rex_profile.log` `1.22 MB` + `banjo_profiler.log` `4.13 MB`, `240 s`, Stage 6 ELF `25a5f53ebe1947a9b3dd4de6349b9283`):**
  * **`[HX] Main Thread` (`2,008` samples: `88.7%` generated PPC, `11.3%` host):** flat workload across physics/animation/AI (`sub_82974FB0` `4.18%`, `sub_82A079C8` `1.99%`, `__savefpr_14` `1.84%`, `sub_8233DE98` `1.74%`, `sub_823C2B58` `1.69%`, `sub_82966690` `1.59%`, `sub_82347B20` `1.34%`).
  * **`XT@82901548` (XAudio2/sound thread, `1,460` samples: `95.5%` gen, `4.5%` host):** top 6 functions account for `71.7%` (`sub_828EBB20` `30.62%`, `sub_8291D918` `15.55%`, `sub_827DBB90` `12.95%`, `sub_8291F8A8` `5.41%`, `sub_828E0700` `4.45%`, `sub_828E0EE0` `3.70%`).
  * **Busy-wait audit (`banjo_profiler.log`):** zero guest spin-waits; all wait time on `[HX] Main Thread` (`20.9%`), `XT@827DFB00` workers (`61–79%`), `XT@82901548` (`29.3%`), and `Audio Worker` (`97.3%`) is spent in genuine OS event/condvar/semaphore waits.
* **CRT hand natives & bulk localized copies (`app/src/cpu/hot/`):**
  * `hand.txt` + `localized.txt`: bound XDK CRT `memset` (`827DBB90 id=82C116F0`, 40 insns) and `memcpy` (`827DBC30 id=82C111C0 exact=r3`, 290 insns) to `banjo_hand_natives.h` (`n_82C116F0` / `n_82C111C0`).
  * `localized_bulk.txt`: generated `240` bulk copies via `tools/switch_hot_bulk.py --min-samples 3` (`242` total localized functions across 12 shards, `~91%` of all sampled guest CPU time, with `THEFT4_HOT_MERGED_LOADS=ON` and `SASRT_HOT_IN_PLACE=ON`).
  * **PC verification (`out/pc_runs/stage7_guard`, 90 s; `out/pc_runs/stage7_poison`, 45 s):** `241/242` copies reached, **`29,192,216` guard comparisons + `5,572,940` prefix-store matches, `0` differences** (`sub_827DBB90` `561,799` compared, `sub_827DBC30` `3,074,839` compared, `0` differences); `banjo_hot_poison_dead=true` passed with `0` crashes and pixel-identical 3D rendering.
* **SDK+App LTO + PGO training & release build:**
  * Instrumented build (`app/out/switch-pgo-gen/renut.nro`, `106.33 MB`, `BANJO_PGO=generate`, `BANJO_SWITCH_LTO=ON`, `SASRT_HOT_IN_PLACE=ON`) trained for `12.5 min` (`renut_016.log`, `75` windows, `0` errors) on real Switch hardware -> `banjo_pgo_1.stream` (`7.61 MB`) merged via `tools/pgo_merge.py` into **`582` `.gcda` files (`7.55 MB`, `sum_max = 1,907,148,875`)** in `pgo-inplace/`.
  * Final optimized build (`app/out/switch-pgo-use/renut.nro`, **`79.63 MB`**, MD5 `261FFF6C2DC9F6436850F306FAE6559A`, `BANJO_PGO=use`, `BANJO_SWITCH_LTO=ON`, `SASRT_HOT_IN_PLACE=ON`, **`0` PGO coverage mismatches**).
* **Final Real-Hardware Stage 7 Benchmark (`renut_017.log`, `74` 10-second windows = `12.3 min`, handheld stock clocks `1020 MHz` CPU / `460.8 MHz` GPU, 4 cores `0xF`):**
  * **Global mean FPS:** **`29.53 fps`** (`min 25.26`, `max 30.04`).
  * **30 FPS lock rate:** **`64/74` windows (`86.5%`) `>= 29.0 fps`**, **`68/74` (`91.9%`) `>= 28.0 fps`**, **`0/74` windows `< 25.0 fps`**.
  * **Render thread & GPU:** `RT 4.4–10.5 ms/frame` (`100.0%` fast draws), `GPU 18.5–26.3 ms/frame` (`0.0 ms` fence waits), `0` errors, `4` initial background `uam` compiles.
  * **Remaining combat bottleneck (`25.26–27.69 fps` in `6/74` heavy battle windows):** XMA audio kicks spike 2.2x–10x during multi-enemy combat (`49,259–54,025` kicks / 10 s vs `4.5k–22.6k` exploration), triggering `1,137–3,753` kick-thread fallbacks and `279–327 ms` lock waits alongside `700–770` draws/frame — prime target for Stage 8 audio/XMA optimization (Opus stand-ins or `system_core_duty_cap_pct` tuning) and polish.

---

## 10. Issue #1 — Switch Foliage Alpha Cutout (`4x4` Bayer Anti-Hole Pass, Option A)

* **Goal:** Eliminate 4×4 screen-door dithering ("holes") on foliage, bushes, grass, and vegetation shadows on Nintendo Switch (especially at `960×540` handheld) at zero runtime CPU/GPU overhead.
* **Implementation (`tools/deko3d_glsl_opt.py`, `pass_majin_foliage_alpha`):**
  * Added static GLSL optimization pass `majin_foliage_alpha` (registered in `PASSES` right before `sel`, pixel shaders only, CLI `--majin-foliage-alpha=solid|smooth|lush|original`, default **`solid`** = `8.0` / uniform `alpha >= 0.50`, matching Windows default and `reNut`'s single-sample A2M `0.50` threshold).
  * Matches only pixel shaders containing `discard;`, a 4×4 Bayer row-select vector (`vec4(8.0, 12.0, 9.0, 5.0)`, `vec4(16.0, 4.0, 1.0, 13.0)`, `vec4(14.0, 2.0, 3.0, 15.0)`), and the 3-level scalar Bayer ternary subtracted from the alpha term (`if (0.0 > (alpha_x16 - bayer)) discard;` and `ps_DBF0EF3F288A42BA`'s kill-flag expression).
  * Added unit test `tools/tests/majin_foliage_alpha_check.py` (`0 failures`, verifies all 4 modes, non-Bayer isolation, and exact 11/736 game shader match).
* **Shader & `uam` Verification (`tools/deko3d_glsl_opt.py --check` + `tools/deko3d_shader_stats.py`):**
  * **Exact match:** **`11/454`** pixel shaders transformed (`ps_1BCDFBCA37D7AE71`, `ps_35F00BC8C9A46795`, `ps_38AAD5D7F99FF12A`, `ps_49DA03150F773B8F`, `ps_516FC47D3FEA76AE`, `ps_8CB227A168BDEF26`, `ps_93C633F5C5C8578D`, `ps_D8140E0B2E55E550`, `ps_DBF0EF3F288A42BA`, `ps_E4A728563C366BB8`, `ps_F3FC031EAEC1A202`); **`0/725`** other shaders altered byte-for-byte; **`0`** `uam` compile failures across all `736` shaders.
  * **Maxwell GPU instruction/register savings (`uam` DCE of the Bayer 4×4 ALU tree):**
    * Total across the 11 shaders: **`3,499` -> `2,869` instructions (`-630` instructions, `-18.01%`)**, **`-50` to `-66` instructions per shader**.
    * GPR drops: `ps_93C633F5C5C8578D` (`20 -> 14`, `-6` GPRs), `ps_DBF0EF3F288A42BA` (`31 -> 29`, `-2` GPRs).
    * Standalone DKSH size across the 11 shaders: **`43,264` -> `36,608` bytes (`-6,656` B)**.
* **Rebuilt Packages, DKSH Cache & Switch PGO+LTO NRO:**
  * GLSL packages: `app/out/renut_switch/deko3d_glsl.bin` and `app/out/renut_switch_release/sd/deko3d_glsl.bin` (`2,649 KB`, `736` shaders).
  * Precompiled DKSH cache: `out/deko3d_shaders/deko3d_shaders.bin` rebuilt via `tools/deko3d_variant_cache.py` (initially `3,642` variants, then merged with Switch `pipeline_list.bin` + `renut_018.log` -> **`4,460` variants, `33,032 KB`, `0` failed**, `0` stages without GLSL; `3,806` keys verified in `deko3d_variants_prepare.txt`).
  * Switch NRO (`app/out/switch-pgo-use/renut.nro`, **`79.6 MB`**, MD5 `dd5a286a10984ca1e3d2041eb8489b17`): rebuilt only `deko3d_glsl_switch.cpp.obj` + `build_stamp.cpp.obj` + LTO link (`0` PPC files recompiled, `pgo-inplace/` 100% valid, `0` PGO mismatches).
  * Packaged for SD testing at `out/switch_packages/2026-12-03_1504_foliage_alpha_solid/COPY_TO_SD_switch_majistic-nx/`.
* **Real-Hardware Verification (`renut_018.log` + `rex_profile.log`, `37` 10-second windows, stock clocks `1020 MHz` CPU / `460.8 MHz` handheld GPU, `540p`, 4 cores `0xF`):**
  * **Visual quality:** Confirmed significant visual improvement on foliage, bushes, grass, and vegetation shadows with zero 4×4 screen-door holes and zero alpha-sorting regressions.
  * **GPU & Render Thread performance (improved vs. Stage 7 `renut_017.log`):**
    * Mean GPU time: **`20.3 ms` -> `18.3 ms`** (`-2.0 ms`); peak GPU time: **`26.7 ms` -> `23.9 ms`** (`-2.8 ms`), maintaining `9.4–20.0 ms` of GPU headroom under the `33.33 ms` budget in all 37 windows.
    * Mean render thread CPU: **`7.1 ms` -> `6.7 ms`**; `0` errors, `0` criticals.
  * **CPU note:** Transient `23.8–25.9 fps` dips during first-time traversal of a new area were traced to `160` runtime `uam` compiles (`62/64` non-Bayer shaders, `uam compile` `66.7–88.8%` CPU — now merged into `deko3d_shaders.bin` above) plus `[HX] Main Thread` (`79.2–85.8%`) and XMA audio bursts (`53k–63k` kicks/10 s) in heavy combat/areas (Stage 8 target).
  * *(Stage 8.4 reminder: mirror `pass_majin_foliage_alpha` into the clean-room web installer so user-generated `deko3d_glsl.bin` matches byte-for-byte.)*

## Visual & GPU Optimization Pass (`2026-12-04`, `docs/VISUAL_AND_GPU_OPTIMIZATION_PLAN.md`)
* **Implemented & Verified Features (all PAL `0.0.0.3`, hot-reloadable via `L+R+(-)` Settings menu):**
  1. **Optimized Glare & Bloom (`app/src/majin/majin_post_effects.cpp`):** `majin_bloom` luminance scale (`0.0 / 0.5 / 0.8 / 1.0`, `0.8` Switch default) + `majin_bloom_stars` (`false` default, bypasses 12–18 StarStreak passes inside `sub_821A2C10` while keeping soft glare intact); `majin_tyndall = false`.
  2. **Tepeu Ambient Dust & Smoke Control (`app/src/majin/majin_post_effects.cpp`):** `majin_tepeu_ambient_vfx = false` default via `REX_EXTERN(sub_8234ACF0)`, suppressing `chara_type == 2 && effect_id != 0 && effect_id != 551` (preserving Area 2 rain `effect_id == 551`).
  3. **Instanced Ground Vegetation Density (`app/src/majin/majin_draw_distance.cpp`):** `majin_foliage_density` (`Off / 25% / 50% / 100%`, `0.0` Switch default) across 61 verified ground-foliage `ins*.pak` IDs with Fisher-Yates shuffle + strict preservation of tree canopies, trunks, `ins104`/`ins106`/`ins314`, architecture, and gimmicks (`-80` to `-130` draws/frame, `-3` to `-5 ms` GPU, eliminates ground grass pop-in).
  4. **Final Composite Shader Mapping, Native `720p` HUD, Working SMAA & Tuned Handheld DRS (`app/majin_switch_defaults.toml`, `app/src/majin/majin_menu_rows.cpp`):**
     * Mapped `banjo_renut_smaa_after_ps = "76E9325EF6938202"` (`KB_shader_KbProcedualCloud.bin` pass 1 / `filterKbPause` unconditional final `1280×720` restore immediately before Scaleform GFx HUD) and set `asura_renut_scale_without_composite_list = false`.
     * Hid inert `msaa_level` row in `AppendMajinRows` (HexaEngine renders `1x` single-sampled).
     * Tuned handheld DRS to 4 clean steps **`540p / 576p / 612p / 648p`** (`banjo_renut_dynamic_handheld_high = 648`, `banjo_renut_dynamic_up_s = 3.5`, `sasrt_dynamic_up_room_ms = 2.5`, `banjo_renut_dynamic_gpu_ms = 29.0`), eliminating `684p`/`720p` oscillation dips seen in `renut_029.log`.
  5. **Camera FOV & Frustum/PSSM Shadow-Cascade Culling Sync (`app/src/majin/majin_camera_fov.cpp`, 22 hooks in `app/config/renut_hooks.toml`):**
     * `majin_fov_scale` (`0.80x` Switch default, max `1.00x` original; hot-reloadable `Camera FOV` menu row) scales projection, `TaskCamera`/master frustum culling, and PSSM shadow cascade frustums (`sub_8218F0D0` / `sub_8218FE38`), keeping the enemy wake-cone (`sub_822A55F8`) at vanilla for gameplay safety.
     * PC A/B (`p5_fov_100` vs `p5_fov_080`): `0` errors, `0` diffs across `>213M` self-checks, `-8.5%` draws/frame (`385.6 -> 352.8`) and `-9.0%` depth/shadow draws even in an enclosed corridor.
  6. **Switch microSD I/O Cache Tuning (`app/majin_switch_defaults.toml`):**
     * Lowered `masseffect_io_ranges_min_kb = 64` (Majin reads `.pak` chunks in `100 KB` blocks, which missed the `256 KB` default floor) and raised `filesystem_keep_open_max = 64`.
* **Real-Hardware Verification (`renut_029.log` `31.5 min` & `renut_030.log` `14 min`, Stock Clocks `1020 MHz` CPU / `460.8 MHz` Handheld GPU, 4 Cores `0xF`):**
  * **Final LTO+PGO NRO (`79,288,517` bytes, `0` PGO mismatches, `0` self-branches in recompiled functions) + `deko3d_shaders.bin` (`4,585` variants, `33,682 KB`, `0` failed):**
    * **`uam 0 compiles` (`100.0%` DKSH cache hit rate across all 14 minutes of Run 30).**
    * **Locked 30 FPS with full visual stack ON (DRS `540–648p` + SMAA + DoF + Bloom `0.8` + Native `720p` HUD + Foliage Off + Draw Distance `70%` + FOV `0.80x`):** mean GPU dropped **`28.02 -> 25.78 ms` (`-2.24 ms`)**, mean p99 GPU **`32.28 ms`**, sustained gameplay **`29.88 fps` overall (`29.95–30.02 fps` at `0.80x` FOV, median 1% low `26.76–28.61 fps`)**, `18,860/18,860` SMAA frames (`100%`), `0` smaller-depth draws, `0` errors.
    * **DRS & Memory:** DRS transitions halved (`114 -> 54`), peak GPU region dropped **`-104 MB` (`838 -> 734 MB`, `~987 MB` free heap)**.
    * **SD I/O Cache:** RAM range-cache hits jumped **`21×` (`16 -> 1,228` hits, `6.0 -> 125.5 MB` served from RAM)**, below-floor uncached reads dropped **`4,203 -> 9`**, slow SD rereads cut **`16 -> 5` (`-69%`)**, and keep-open handle reuses more than doubled (`37 -> 78`).

## False Save-Write Failure Dialog Fix (`2026-12-04`, `app/src/majin/majin_save_fix.cpp`)
* **Symptom:** Saving at a statue wrote all `40,928` bytes to `save0X.dat` cleanly, yet the game always displayed *"Save Data write failed. Select another storage device."* (*"Falha ao gravar dados. Selecione outro dispositivo de armazenamento."*).
* **Root Cause (PAL `0.0.0.3` disassembly of `sub_821B9A00` + `sub_8267B510` + `NtWriteFile_entry`):**
  1. `sub_821B9A00` opens `save0X.dat` with `FILE_FLAG_OVERLAPPED` and calls `WriteFile` (`sub_8267B6C8`). ReXGlue's `NtWriteFile_entry` writes all `40,928` bytes synchronously (`overlapped->Internal = 0`, `InternalHigh = 40928`) and returns `X_STATUS_PENDING` because the handle is async, so `WriteFile` sets thread `LastError = ERROR_IO_PENDING (997)` and returns `FALSE`.
  2. `sub_821B9A00` immediately advances to state 4 (`loc_821B9E48`) and polls `GetOverlappedResult` (`sub_8267B510`, `bWait = FALSE`). Because the write already completed, `sub_8267B510` returns `TRUE (1)` and `40,928` bytes **without clearing `LastError`**, leaving stale `997`.
  3. `sub_821B9A00` calls `GetLastError()` unconditionally and dispatches on `997` to `loc_821BA008` — an original Xbox 360 copy-paste bug that writes `r31+516 = 4` (failure) and `r31+84 = 1` (write error) instead of `r31+516 = 2` (success), unlike the `0` and `996` branches in `sub_821B9A00` and unlike `sub_821BA210` (load) / `sub_821BAD00` (create). On real 360 hardware the first poll always saw `STATUS_PENDING`, setting `LastError = 996` (`ERROR_IO_INCOMPLETE`) and routing completion through the `996` success branch.
* **Fix (`app/src/majin/majin_save_fix.cpp`):**
  * Hooks XDK `GetOverlappedResult` (`REX_EXTERN(sub_8267B510)`): when `__imp__sub_8267B510` returns `TRUE (1)`, if thread `LastError` (`__imp__sub_8267D418`) is stale `997` (`ERROR_IO_PENDING`) or `996` (`ERROR_IO_INCOMPLETE`), clears it to `0` (`ERROR_SUCCESS`) via `__imp__sub_8267D3C8`.
  * Routes `sub_821B9A00` (save), `sub_821BA210` (load), `sub_821BAD00` (create 3 slots), and `sub_821B9278` (enumerate slots) cleanly through their explicit `GetLastError() == 0` success branches (`r31+516 = 2`, `r31+84 = 0`), while leaving all non-save streaming callers (which only read `GetLastError` when `GetOverlappedResult` returns `FALSE`) unaffected.
* **Verification:**
  * **PC before/after (`out/pc_runs/save_before3` vs `save_after` + `save_fresh`):** reproduced *"Save Data write failed. Select another storage device."* before the fix; after the fix, overwriting Slot 1 displays **"Save complete."** with live updated timestamp/playtime (`2:02:31 -> 2:02:34`), and creating a brand-new `KB_SAVE_0` container (`save00`–`save02.dat`) on a fresh empty profile succeeds directly into the opening cutscene with `0` errors and `0` self-check diffs across `>144M` checks.
  * **Switch LTO+PGO NRO (`out/switch_packages/2026-12-04_1725_save_fix/majistic-nx.nro`, `79,288,517` bytes):** `0` PGO mismatches, `0` self-branches in recompiled functions, `.text.sub_8267B510` confirmed linked from `majin_save_fix.cpp.obj` in `renut.map`, and **confirmed fixed on real Nintendo Switch hardware** (clean save completion with no error dialog).

## Custom Switch NRO Icon (`2026-12-04`, `tools/switch/icon/majin_icon.jpg`)
* Packaged custom `256×256` Majistic NX icon as baseline JPEG (`SOF0`, RGB 4:4:4, `37,846` bytes, matching `libnx/default_icon.jpg`) at `tools/switch/icon/majin_icon.jpg` (lossless source archived at `tools/switch/icon/majin_icon.png`), automatically picked up by `app/CMakeLists.txt` (`RENUT_ICON`).

## Kenney.nl Nintendo Switch Button Prompts (`2026-12-04`, `app/src/majin/majin_switch_prompts.cpp`)
* **Overview:** Replaces all **36** Xbox 360 Scaleform button prompt textures in Majin (PAL `0.0.0.3`: `fdds1.pak`, `fdds2.pak`, `optionfdds.pak`) with crisp **`128×128` RGBA8** Nintendo Switch icons from **Kenney.nl Input Prompts 1.5A (CC0 1.0 Universal, public domain; `LICENSES/kenney-input-prompts.txt`)**, embedded directly in the NRO (`34` deduplicated PNGs, `191,727` bytes total, zero copyrighted game assets in git and zero external SD files needed).
* **Rendering & Framing (`app/src/renut_engine/gpu/render/textures.cpp`, `app/src/majin/majin_switch_prompts.cpp`):**
  * Matches each original `32×32` / `64×64` DXT5 level-0 texture via 64-bit FNV-1a (`0` collisions across all 36 PAL `0.0.0.3` entries) only at create/upload time (`0` per-frame steady-state overhead).
  * Composites Kenney's transparent interior cutouts and `*_outline` pressed/unavailable states over opaque `#141418` dark fill and frames each icon onto the exact Scaleform anchor bounding box (matching `Majin Recomp`'s `xbox_hd` offsets), then decodes via `rex::ui::DecodeImageRGBA` into a `128×128` 8-level alpha-weighted RGBA8 mipmap chain on both D3D12 (PC) and deko3d (Switch).
* **Live Layout Sync & In-Game Toggle (`majin_button_prompts`):**
  * Hot-reloadable **`Button Prompts`** row in `L+R+(-)` Settings (`app/src/majin/majin_menu_rows.cpp`, default `"switch"` in `app/majin_switch.toml` and `app/majin_switch_defaults.toml`):
    * **`Switch (Auto)`** (`"switch"`): automatically mirrors `input_xbox_layout` live (`false` -> Letters `A/B/X/Y`; `true` -> physical Position `B/A/Y/X`), plus `L/R`, `ZL/ZR`, `+/-`, `L/R` sticks, stick clicks, and Switch D-Pad.
    * **`Switch (Letters)`** (`"switch_letters"`), **`Switch (Position)`** (`"switch_position"`), **`Xbox 360`** (`"original"`).
  * `AdvanceTextureFrameLocked()` detects any live change to `majin_button_prompts` or `input_xbox_layout` and retires only cached prompt textures (`is_prompt_texture`), swapping every on-screen prompt on the very next frame with zero restart.
* **Verification:**
  * **PC visual & functional checks (`out/pc_runs/prompts_letters`, `prompts_position`, `prompts_controls`, `prompts_original`):** verified pixel-accurate alignment and crisp contrast across Select Game Data (`A/B/X/Y`), Statue interact (`X`), Gameplay HUD (`X Throw Rock / R-Stick Aim`), Majin Command Diamond (`L` Roar + physical Switch `X/Y/A/B` solid/outline states + `ZR` Command Majin), Hero Status / Options (`ZL/ZR`, D-Pad, `A/B/X`), full Controls diagram (all 16 Switch icons), and vanilla `Xbox 360` fallback; `0` self-check diffs across `>153M` checks.
  * **Switch LTO+PGO NRO (`out/switch_packages/2026-12-04_1847_switch_prompts/majistic-nx.nro`, `79,533,070` bytes):** `0` PGO mismatches, `0` self-branches in recompiled functions, custom `37,846` B `majin_icon.jpg` verified intact in `ASET`, deployed via MTP to `SD:/switch/majistic-nx/majistic-nx.nro`.
