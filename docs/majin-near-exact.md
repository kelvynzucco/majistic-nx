# Majistic NX — Stage 6 Runtime Censuses & Near-Exact Audit

> **Game:** *Majin and the Forsaken Kingdom* (Xbox 360 PAL `0.0.0.3`, Title ID `4E4D0816`, Media ID `67BD87EF`)
> **PC Census Build:** `app/out/pc/renut.exe` (`BLUR_FPCR_ONE_MODE=OFF`, `SASRT_HOT_GUARD_FORMS=ON`, `SASRT_HOT_IN_PLACE=OFF`, `REX_DIET_CENSUS_ON`)
> **Runs Analyzed:**
> - `out/pc_runs/stage6_census_default` (`120 s` active gameplay, 11 × 10 s windows, default surround `0x00010001`)
> - `out/pc_runs/stage6_audio_stereo` (`45 s` active gameplay, `audio_speaker_config = 1`)
> - Real-hardware Stage 5 profile (`renut_009`–`012.log`, `rex_profile.log` at stock clocks `1020 MHz` CPU / `460.8 MHz` GPU, 4 cores `0xF`)

---

## 1. CG-13 Single Flush Mode (`BLUR_FPCR_ONE_MODE`)

* **Flush-mode switches eliminated:** **`~180,565 / s`** (`90,392` FPU-mode regions/s; each switch is an `msr fpcr` on Cortex-A57).
* **Denormal/underflow census (`tools/census_sites.py --denormal`):** `36,548` cumulative hits across `31` sites:
  * `33.3%` (`12,180`): `banjo::FormsSelfCheck` (deliberate boot-time instruction self-check).
  * `66.3%` (`24,228`): VMX vector instructions (`vaddfp128` `sub_828E0700`, `vmaddfp` `sub_824E71A0`, `vmulfp128` `sub_824E75B0`, `vmsum4fp128` `sub_829A6128`, `vmaddcfp128` `sub_82918D80`) — Xbox 360 VMX already flushes denormals to zero.
  * `0.4%` (`140`, ~`1.1 / s`): `sub_82A079C8` (`renut_recomp.34.cpp:33477`, `lfs f22, 196(r1)`) — harmless load.
* **Verdict:** **PASS — keep `BLUR_FPCR_ONE_MODE=ON` on Switch.**

---

## 2. Near-Exact Compile-Time Switches (`BLUR_NEAR_EXACT`)

| Switch | ID | Census Count (120 s Gameplay) | Verdict | Switch Build Setting |
| :--- | :---: | :--- | :---: | :--- |
| `REX_NX_SNAN_PASS` | `#1` | `0` signalling NaNs at float copy stores | **PASS** | Enabled (`BLUR_NEAR_EXACT=ON`) |
| `REX_NX_FCTI_NO_NAN` | `#2` | `31` NaNs into float-to-int conversions | **FAIL** | **OFF** (excluded by default) |
| `REX_NX_DIV_NO_CHECK` | `#17` | `0` signed div-by-zero, `0` `INT_MIN / -1`, `0` unsigned div-by-zero | **PASS** | Enabled (`BLUR_NEAR_EXACT=ON`) |
| `REX_NX_FCMP_NO_UN` | `#41` | **`114,752` float compares with NaN** | **FAIL** | **OFF (`-DBLUR_NX_SKIP=REX_NX_FCMP_NO_UN`)** |
| `REX_NX_VMINMAX_FAST` | `#42` | `0` differing lanes of `159,744` | **PASS** | Optional (`BLUR_NX_ONLY` only; kept exact by default) |
| `REX_NX_XER_SO_ZERO` | `#5` | `0` integer compares copying `XER[SO] = 1` | **PASS** | Enabled (`BLUR_NEAR_EXACT=ON`) |
| `REX_NX_NO_TRAPS` | `#19` | Traps only log | **PASS** | Enabled (`BLUR_NEAR_EXACT=ON`) |
| `REX_SSASR_PURE_FLUSH` | — | `39,690,510` denormal singles through float copy pairs | **FAIL** | **OFF** (`SSASR_NON_EXACT=OFF`) |

---

## 3. Indirect Call Promotions (`app/indirect_promotions.txt`)

* **Census (`banjo_diag_indirect_census`):** **`1,645,518` indirect calls/s** (`172,928,859` total across `4,578` sites).
* **Single-target dominance:** `4,175` sites (`75.7%` of all calls) always or nearly always dispatch to one target; `91.4%` of all calls hit their site's top target.
* **Promotions generated (`tools/indirect_promotions.py`):** **`442` sites promoted** (`43` chained 2–3 target guards, `34` dominant guards), catching **`86.3%` of all indirect calls** (`~1.42M` indirect calls/s turned into guarded direct calls).
* **Verdict:** **PASS — installed to `app/indirect_promotions.txt` and applied via `tools/post_codegen.py`.**

---

## 4. Threading Keys Census (Ports 401–404) & Switch 4-Core Layout

| Key | Census Measurement (avg/s) | Threshold | Verdict |
| :--- | :--- | :---: | :---: |
| `kernel_handle_lookup_striped` | **`16,405` handle lookups/s (`240` lock-blocked)** | `>= 10,000` or `blocked > 0` | **PASS — ENABLE** |
| `kernel_critsec_direct_futex` | **`125` critical-section waits/s** (`12,157` enters/s) | `>= 100` | **PASS — ENABLE** |
| `thread_mutant_acquire_fast` | **`1,444` mutant waits/s** | `>= 1,000` | **PASS — ENABLE** |
| `thread_event_pulse_exact` | `0.0` `PulseEvent/s`, `0.0` `SignalObjectAndWait/s` | `> 0` and `> 0` | **OFF** |

### Switch 4-Core Thread Placement (from Stage 5 `rex_profile.log`)
* Under `banjo_system_core = 1`, Cores `0–2` (`mask 0x7`) ran at `233–247%` (`[HX] Main Thread` `73–79%`, `XT@82901548` `47–50%`, `XT@827DFB00` workers `~75%`, `renut render` `20%`, `XMA Decoder` `8%`) while **Core 3 (`mask 0x8`) sat 93% idle** (`renut stage 4.1%` + `Audio Worker 2.5%`).
* Stage 6 Switch layout (`app/majin_switch_defaults.toml`):
  * `banjo_system_core = 2`: allow guest worker threads to overflow onto Core 3 alongside system/audio threads.
  * `banjo_system_core_xma = true` + `system_core_duty_cap_pct = 25`: move `XMA Decoder` (`8%`, priority `0x2B`) off Cores `0–2` onto Core 3 with a safe 25% duty cap.
  * `asura_switch_ui_thread_off_core0 = true`: keep `main (UI)` (`priority 0x2C`) off Core 0.
  * `switch_thread_priorities = "[HX] Main=0x3A"`: raise `[HX] Main Thread` one priority step above background `XT@827DFB00` workers (`0x3B`).

---

## 5. Audio Stereo Mix Census (`6.4`)

* Default surround (`audio_speaker_config = 0x00010001`): `FL 1876 FR 1876 C 1876 LFE 1876 RL 1876 RR 1876`.
* Analog stereo test (`audio_speaker_config = 1`): **`FL 1876 FR 1876 C 1876 LFE 1876 RL 1876 RR 1876`** (Majin ignores `audio_speaker_config` and mixes all 6 surround channels natively).
* **Verdict:** **Keep default `audio_speaker_config = 0x00010001`** (do not override); enable **`audio_switch_pump_pairs = true`** on Switch to halve audio pump tick overhead (`10.7 ms` pairs).

---

## 6. Render-Thread Host-50 Census & Turn-Offs (`6.5`)

* `draw sources`: `78,152` immediate, **`0` replayed command buffers** → **`ultimate_renut_replay_inherit_same = false`**.
* `sasrt_gpu_skip_inert_draws`: **`0` inert draws** → **`sasrt_gpu_skip_inert_draws = false`**.
* `blur_renut_stack_surface_headers`: **`0` of `109,772` draws** bound stack surfaces → **`blur_renut_stack_surface_headers = false`**.
* `N13 tags`: `69–78%` of marked deltas carry a tag, `30–36` checks/s with **`0` misses** → **`banjo_renut_tags_check = 256`**.
* `delta layout guard`: `32` clean looks (`4,096` marked groups, `167` changed, every change marked) → **retired cleanly**.

---

## 7. Generated-Code & Guard Self-Checks (`6.7`)

* `210,045,894` RO constant loads verified → **`0 differences`**.
* `663,372,716` `r1` mirror calls verified → **`0 differences`**.
* `3,289,254` stack forwards verified → **`0 differences`**.
* `2,276,231` critical section PCR owners verified → **`0 differences`**.
* `177,183,638` flush-mode flow checks verified → **`0` unexpected switches**.
* Stack-frame elisions (`BANJO_GEN_*_ELIDE`) and `REX_SSASR_LOOSE_BARRIERS` remain **OFF** (deferred unless Stage 7 hardware profiling requires them).

---

## 8. Post-Promotion PC Verify & Real-Hardware Stage 6 Validation

* **PC Verify (`out/pc_runs/stage6_verify`, `60 s` gameplay with 442 indirect promotions + all 3 threading keys + render-thread turn-offs):**
  * **`51,180,843` promoted indirect calls verified → `0 differences`**.
  * `278,541,138` `r1` mirrors, `237,990,622` flush-mode flow checks, `83,545,751` RO loads, `1,402,703` PCR owners, `1,282,957` stack forwards → **`0 differences`**.
  * `0` errors, `0` thread stalls, `1,875/1,875` clean audio frames, locked `30.00 fps`.
* **Real-Hardware Switch Benchmark (`renut_013.log` 4-core `0xF` + `renut_014.log` 3-core `0x7`, `rex_profile*.log`, stock `1020 MHz` CPU / `460.8 MHz` GPU, NRO `71.6 MB` MD5 `25a5f53ebe1947a9b3dd4de6349b9283`):**
  * **Floor FPS lifted in heavy outdoor areas:** Stage 5 dips of `22.60–23.05 fps` raised to **`24.72–29.97 fps`** (`0` windows below `24.7 fps` across 31 × 10 s windows in 4-core mode).
  * **Core 3 unlocked (`banjo_system_core = 2`, `[HX] Main=0x3A`, `banjo_system_core_xma = true`):** Total CPU scaling reached `235–275%` across all 4 cores (`mask 0xF`), `0` errors, `0` page faults, `0` runtime `uam` compiles.
  * **Audio (`audio_switch_pump_pairs = true`):** `471/471` non-zero PCM buffers, `0` saturated samples, clean playback confirmed by user.
  * **Remaining bottleneck for Stage 7:** Single-thread guest CPU in `[HX] Main Thread` (`74–79.5%` on 1 core) + `XT@82901548` (`47–50%`), only `~15–20%` below a locked `30.00 fps` floor — directly targeted by Stage 7's 2 ms hardware sampling, localized hot copies (`SASRT_HOT_IN_PLACE=ON`), and SDK+App LTO + PGO.
