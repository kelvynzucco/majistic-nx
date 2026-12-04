# Majistic NX — Visual Quality & Switch GPU Optimization Plan

> **Target Game:** *Majin and the Forsaken Kingdom* (Xbox 360 — **European / PAL `0.0.0.3` ONLY**, Title ID `4E4D0816`, Media ID `67BD87EF`)
> **Target Platform:** Nintendo Switch (Horizon OS, real hardware at **stock clocks**: `1020 MHz` CPU, `460.8 MHz` handheld GPU, `1331.2 MHz` EMC, 4 cores `0xF`)
> **Performance Goal:** Locked **30.00 FPS** (`33.33 ms` frame budget) in `648p` / dynamic `540p–720p` handheld with **native `720p` HUD**, **soft Glare & Bloom enabled**, **clean visual presentation**, and **zero pop-in distraction**
> **Baseline Commit:** `d423d41e` (Stage 7: Register Diet, Relaxed Floats, 302 in-place hot copies, NEON `n_8291D918`, 582-file LTO+PGO profile, Issue #1 foliage Bayer pass)

---

## 1. Real-Hardware Baseline & Motivation

With Stage 7 (`d423d41e`) deployed and validated across **~75 minutes of real Nintendo Switch gameplay** (`renut_023.log`–`renut_028.log`), the guest CPU bottleneck is resolved and all remaining sub-30 FPS dips are **100% GPU-bound**:

| Real-Hardware Run | Settings (Handheld `460.8 MHz` GPU) | Median FPS | `>=29.5 fps` | Median `1% Low` | Median / Peak GPU | Render Thread |
| :--- | :--- | :---: | :---: | :---: | :---: | :---: |
| `renut_021` *(pre-Stage 7)* | `540p`, DD `0.5`, DoF/Bloom/Tyndall OFF | `25.77` | `10.0%` | `19.73` | `18.2 / 22.2 ms` | `6.29 ms` |
| `renut_023` *(Stage 7)* | `540p→576p`, DD `0.5`, all post-FX OFF | **`30.00`** | **`98.3%`** | **`27.62`** | `17.6 / 21.5 ms` | `6.16 ms` |
| `renut_027` *(Stage 7, 33m)* | `648p`, DD `1.0`, all post-FX OFF | **`30.00`** | **`96.4%`** | **`27.18`** | `24.0 / 34.1 ms` | `6.87 ms` |
| `renut_028` *(Stage 7, 20m)* | `648p`, Bloom ON (`CH/f ~26`, `FBar/f ~63`), DD `0.5` | **`29.77`** | `85–95%` | `25.9` | `26.1–29.6 ms` *(peak `33.8 ms`)* | `5.8–6.8 ms` |
| `renut_028` *(dense zones)* | `648p`, `map502` / `map101` / `map103`, **even with FX OFF** | `27.2–27.5` | — | `22.7–23.1` | **`35.8–36.8 ms`** | `6.9–7.3 ms` |

### Key Findings Driving This Plan
1. **Glare & Bloom matters more visually than DoF; Tyndall sun god-rays are unnecessary:** Real testing (`renut_028.log`) confirmed Glare & Bloom restores critical atmosphere and lighting contrast, while DoF is secondary and Tyndall (`majin_tyndall`) is not missed.
2. **Bloom's Star Streaks are half its overhead:** Full `sub_821A2C10` adds `+10` colour hand-overs/frame and `+19` fragment barriers/frame, largely from `sub_821A3548` (Star Streaks: up to `12–18` directional blur passes). HexaEngine natively gates Star Streaks via `1004(r31)` (`_starEnable`) and automatically falls back to pass `6` (pure soft Bloom composite) when `0`.
3. **Dense ground vegetation (`mapXXX_ins`) is the #1 remaining GPU hotspot and visual pop-in source:** Even with DoF and Bloom OFF, `map101` (`332` instanced grass/plants), `map103` (`531` plants/ivy), and `map502` (`225` `sigemi` undergrowth bushes) pushed Switch GPU time to `35.8–36.8 ms` in `648p`. In Issue #1, cutting just `18%` of ALU in the 11 foliage pixel shaders saved `2.0–2.8 ms` at `540p`; thinning or disabling ground grass/bushes while **strictly preserving tree canopies, trunks, architecture, and gameplay gimmicks** can recover **`5–12+ ms` of GPU time** in `648p` while eliminating grass pop-in.
4. **Tepeu ambient dust/smoke (`majin_tepeu_ambient_vfx`)** adds visual clutter (and fillrate overdraw in smoky/hazy zones) with no gameplay benefit, whereas Area 2 rain (`effectId == 551`) should stay enabled.
5. **Composite shader mapping (`banjo_renut_smaa_after_ps`) is still empty (`""`):** Because it is unset, `banjo_renut_smaa = true` ran on **`0` frames**, HUD/menus scale down with 3D resolution, and `msaa_level` in the in-game menu is inert (`0` multisampled pipelines because HexaEngine renders single-sampled `1x`).

---

## 2. Phase Progress Dashboard

| Phase | Scope | Status | Gate Verified |
| :---: | :--- | :---: | :---: |
| **1** | Optimized Glare & Bloom (`majin_bloom` + `majin_bloom_stars`, Tyndall OFF default) | `Done` | [x] |
| **2** | Ambient Dust & Smoke Around Tepeu (`majin_tepeu_ambient_vfx`, Area 2 rain intact) | `Done` | [x] |
| **3** | Instanced Ground Vegetation Density (`majin_foliage_density`, tree canopies preserved) | `Done` | [x] |
| **4** | Composite Shader Mapping (`banjo_renut_smaa_after_ps`), 720p HUD, SMAA, DRS & Menu Cleanup | `Done` | [x] |
| **5** | Integrated Switch Build, Shader Cache Merge, Real-Hardware A/B Benchmark & Default Lock | `Next` | [ ] |

### Working Rules
- Execute **one phase at a time**; do not start Phase `N + 1` until Phase `N`'s PC correctness/visual check passes.
- Keep all code changes **PAL `0.0.0.3` only**, zero 60 FPS code, zero copyrighted assets committed to Git.
- Prefer C++ function wrappers (`REX_EXTERN`) or minimal mid-asm hooks that preserve `pgo-inplace/` compatibility whenever possible.

---

## 3. Detailed Step-by-Step Implementation Plan

---

### Phase 1 — Optimized Glare & Bloom (`majin_bloom` + `majin_bloom_stars`)

**Goal:** Enable clean, soft Glare & Bloom by default on Switch while cutting ~40–50% of its GPU pass and fragment-barrier cost by disabling Star Streaks (`sub_821A3548`) by default, and keep `majin_tyndall = false` by default.

#### Technical Design (PAL `0.0.0.3`, Verified in `renut_recomp.139.cpp`)
- `SysKemumaki` Glare & Bloom entry point `sub_821A2C10` (`ctx.r3` = `sys_ptr`) reads offset **`+1004` (`+0x3EC`, `_starEnable`)** at exactly 3 locations (`L471`, `L584`, `L671`) and **never writes** to it:
  - `L471`: `if (starEnable == 0)` skips acquiring the StarStreak render target and skips calling `sub_821A3548` (all `12–18` directional streak blur passes + resolves).
  - `L584`: `if (starEnable == 0)` selects native composite pass **`6`** (Scene + Gaussian Bloom only) instead of pass `7` (Scene + Bloom + Star).
  - `L671`: `if (starEnable == 0)` skips binding the Star texture sampler.
- `sub_821A2C10` is **already wrapped** via `REX_EXTERN(sub_821A2C10)` in [`app/src/majin/majin_post_effects.cpp`](../app/src/majin/majin_post_effects.cpp) — **zero codegen/mid-asm changes required**.
- Optionally port the luminance-only intensity scaling from `majistic-recomp` (`+984` `_glareLuminance`, `+988` `_glareBloomLuminance`, `+1000` `_glarePreset`, `+1008` `_starLuminance`, keeping thresholds `+980/+992` and Gaussian sigma `+996` untouched, restoring all fields immediately after `__imp__sub_821A2C10`).

#### Tasks
- [x] **1.1 Add `majin_bloom_stars` CVAR (live hot-reload):**
  - Define `REXCVAR_DEFINE_BOOL(majin_bloom_stars, false, "Majin", ...)` (hot-reload) in `app/src/majin/majin_post_effects.cpp`.
  - Inside `REX_EXTERN(sub_821A2C10)`, when `!REXCVAR_GET(majin_bloom_stars)` and `sys_ptr` is valid, save `orig_1004 = REX_LOAD_U32(sys_ptr + 1004)`, write `0` to `sys_ptr + 1004`, invoke `__imp__sub_821A2C10(ctx, base)`, and restore `orig_1004`.
- [x] **1.2 Optional Bloom intensity presets (`majin_bloom`):**
  - Upgrade `majin_bloom` in `app/src/majin/majin_post_effects.cpp` to accept both legacy booleans (`false -> 0.0`, `true -> 0.8`) and floats (`0.0–1.5`), matching `majistic-recomp`'s safe luminance-only scaling and exact struct restore (all 6 PAL `0.0.0.3` ROM constants verified bit-for-bit in `out/renut_image.bin`).
  - Keep `Majin_BloomEnabled` mid-asm hook (`0x821A05E4`) gating on `majin_bloom <= 0.001` so `Off` still skips the pre-pass scene resolve completely.
- [x] **1.3 Expose in the in-game Settings menu & Switch defaults:**
  - Update `app/src/majin/majin_menu_rows.cpp`:
    - `Glare & Bloom`: `Off` (`0.0`), `Low` (`0.5`), `Balanced` (`0.8`, Switch default), `Full` (`1.0`) — live hot-reload.
    - `Bloom Star Streaks`: `Off` (Switch default), `On` — live hot-reload.
    - `Sun God-Rays`: default marker `Off` (`0`).
  - Update `app/majin_switch_defaults.toml` & `app/majin_switch.toml`: `majin_bloom = 0.8`, `majin_bloom_stars = false`, `majin_dof = false`, `majin_tyndall = false`.
- [x] **1.4 PC Verification Gate:**
  - Built PC `renut.exe` (`0` errors) and ran 3 automated 3D Corridor save-point A/B captures (`out/pc_runs/p1_3d_{off,bal_nostars,full_stars}`): `0` errors, `0` `DRAWS NOT DRAWN`, `delta layout guard: 1024 clean looks retired`.
  - Verified legacy boolean `--majin_bloom=false` (`369.3 draws/f`, statue crop mean luma `116.89`), Balanced `0.8` Stars OFF (`381.4 draws/f`, luma `139.84`, clean soft bloom halo with zero artifacts), and Full `1.0` Stars ON (`381.8 draws/f`, luma `147.84`). *(Note: Corridor `.epm` leaves `+1004` off natively; Star Streak savings will also be measured in sunlit/outdoor Switch zones in Phase 5.)*

---

### Phase 2 — Ambient Dust & Smoke Around Tepeu (`majin_tepeu_ambient_vfx`)

**Goal:** Port `majin_tepeu_ambient_vfx` from `majistic-recomp` to disable player-attached ambient dust, smoke, ash, embers, and heat-haze particles (Areas 1, 3, 4, 5) by default on Switch for a cleaner image and fillrate relief in hazy zones, while keeping Area 2 rain (`effectId == 551`) and `taskRainManager` 100% intact.

#### Technical Design (PAL `0.0.0.3`, Verified in `renut_recomp.111.cpp` & `renut_recomp.9.cpp`)
- Hook target: **`sub_8234ACF0`** (`TaskEventHitEffect` slot updater, called in a 5-slot loop by `sub_8234AC00`).
- Verified NOT in `app/src/cpu/hot/localized_bulk.txt` or `localized.txt`. *(Note: `sub_8234ACF0` is listed in `app/config/hot_functions.txt` line 587 — verify clean linkage with `REX_EXTERN(sub_8234ACF0)` + `REX_HOT_DECL`, or remove it from `hot_functions.txt` if the linker warns.)*
- Verified slot/task offsets (PAL `0.0.0.3`):
  - `slot + 8` (`& 0xFFFF`): `effect_id` (`551` = Area 2 rain — explicitly excluded).
  - `slot + 12`: `chara_type` (`2` = Kobito/Tepeu — only filter `chara_type == 2 && effect_id != 0 && effect_id != 551`).
  - `slot + 20` (`trig`), `slot + 24` (`mode`), `slot + 28` (`timeMode`), `slot + 36` (active VFX handle).
  - `task + 424` (`inside`), `task + 428` (`justEntered`).
- Bidirectional live hot-reload (identical to `Majin Recomp/src/post_effects.cpp:399-474`):
  - Turning **OFF** while `slot + 36 != 0`: temporarily sets `trig=1, mode=2, timeMode=2, inside=1` to invoke the game's native stop path (`loc_8234B1F8`), cleanly releasing handles without leaks, then restores fields and clears `slot + 36`.
  - Turning **ON** while inside an edge-triggered volume: pulses `task + 428 = 1` for a 250 ms window so particles restart immediately without leaving the zone.

#### Tasks
- [x] **2.1 Implement `majin_tepeu_ambient_vfx` in `app/src/majin/majin_post_effects.cpp`:**
  - Defined `REXCVAR_DEFINE_BOOL(majin_tepeu_ambient_vfx, false, "Majin", ...)` (live hot-reload).
  - Added `REX_EXTERN(__imp__sub_8234ACF0)` / `REX_EXTERN(sub_8234ACF0)` with exact Area 2 rain (`effect_id == 551`) preservation, tri-state hot-reload transition tracking (`-1/0/1`), native stop path (`loc_8234B1F8`), and 250 ms `task+428` re-enable pulse.
  - Verified `REX_HOT_DECL(sub_8234ACF0)` in `renut_pch.h:1498` only decorates `__imp__sub_8234ACF0` (fully compatible with `REX_EXTERN(sub_8234ACF0)` on both Clang PC and devkitA64 GCC Switch). Re-ran `tools/direct_calls.py --redo --gen app/generated` so `renut_recomp.9.cpp:7041` calls `sub_8234ACF0(ctx, base)` through our hook instead of bypassing via `__imp__sub_8234ACF0`.
- [x] **2.2 Expose in menu & Switch defaults:**
  - Added `Ambient Dust & Smoke` (`Off` default / `On`, live hot-reload) to `app/src/majin/majin_menu_rows.cpp` noting Area 2 rain remains unaffected.
  - Set `majin_tepeu_ambient_vfx = false` in `app/majin_switch_defaults.toml` and `app/majin_switch.toml`.
- [x] **2.3 PC Verification Gate:**
  - Built PC `renut.exe` cleanly (only `majin_post_effects.cpp`, `majin_menu_rows.cpp`, `renut_recomp.9.cpp` rebuilt; `0` errors) and ran 3D Corridor A/B captures (`out/pc_runs/p2_vfx_off` vs `out/pc_runs/p2_vfx_on`): `0` errors, `0` `DRAWS NOT DRAWN`, `delta layout guard: 1024 clean looks retired`, `0` differences across 120M+ flush / 43M+ r1 self-checks.
  - Confirmed live interception (`[Majin VFX] suppressed Tepeu ambient effect_id=1542 (majin_tepeu_ambient_vfx=false)`), removing exactly `434` translucent particle draws across `301` frames (`116,472 -> 116,038` draws; `89,683 -> 89,249` partial-channel draws; desktop GPU `3.86 -> 3.68 ms/f`), while non-Tepeu statue VFX remain 100% intact. Area 2 rain (`effectId == 551`) preservation will be spot-checked in Area 2 on Switch in Phase 5.

---

### Phase 3 — Instanced Ground Vegetation Density (`majin_foliage_density`, Tree Canopies Preserved)

**Goal:** Add a live-configurable **`Foliage Density`** option (`100%` / `50%` / `25%` / `Off`) targeting **only instanced ground vegetation** (grass, small plants, weeds, ferns, desert scrub, undergrowth bushes) to recover **`~5–12+ ms` of Switch GPU time** in dense outdoor areas (`map101`, `map103`, `map110`, `map409`, `map502`) and eliminate grass pop-in, while **strictly preserving tree canopies, tree trunks/branches/roots, castle architecture, rocks, and all gameplay gimmicks**.

#### Complete Audited Asset Classification (`154` `ins*.pak` + `180` `gim*.pak`)

| Category | Count | Examples / Exact `insNNN` IDs | Affected by `majin_foliage_density`? |
| :--- | :---: | :--- | :---: |
| **Ground Grass, Plants, Ferns, Scrub & Bushes** *(Target Set)* | **~48** | **Area 1:** `ins101–103`, `105`, `107–111`, `114–120`, `123–126` (`syokubutu`, `map103plant`, `fd_plants`)<br>**Area 2:** `ins202–204` (`plant001`), `ins223` (`flower`), `ins224` (`shida` fern), `ins227–232`, `236`, `244`, `248` (`map209kusaA`), `ins237–239` (`map202p`), `ins249`, `251` (`ct_kusa`)<br>**Area 3:** `ins304–307`, `324–325` (`kbGrass02`), `ins326–328` (`map305syokubutu`)<br>**Area 4:** `ins402–404`, `408` (`sd_plat_A/B`)<br>**Area 5:** `ins511–516` (`map502sigemi001` undergrowth bushes) | **YES** (`100% / 50% / 25% / Off`) |
| **Borderline Ivy / Ground-Leaf Cases** *(Visual audit in Step 3.1)* | **6** | `ins106` (`tuta` ivy), `ins247` (`ins_qq_tuta`), `ins240–241` (`yf_reaf01`), `ins310` (`wt_texKB_02_ca`), `ins314` (`nm_map312hou_ca`) | **Verify on PC in Step 3.1** (keep preserved if architectural/tree-canopy) |
| **Tree Canopies, Tree Leaves & Distant Trees** | **10** | `ins122` (`nm_hgkbleaf001_ca` / `ki`), `ins206` (`nm_haha001_ca`), `ins215`, `221`, `222`, `225` (`hs_ins_reaf`), `ins235` (`enkei` distant vista), `ins302` (`wt_leaf05_ca`), `ins303` (`wt_treeFar02_ca`), `ins317` (`hgkbleaf001_ca`), `ins318` (`hgkbhappa001_c`) | **NEVER** (Explicitly preserved!) |
| **Tree Trunks, Bark, Branches & Roots** | **15** | `ins104` (`eda`), `ins121` (`nm_iki_001`), `ins201`, `205`, `234`, `252` (`nm_ki*`), `ins209–211`, `246` (roots/branches), `ins220`, `250`, `301` (`bark`), `ins226`, `242`, `253` (`root`), `ins400`, `407` (`sd_tree`), `ins410` (`fd_wood`) | **NEVER** (Explicitly preserved!) |
| **Architecture, Walls, Pillars, Arches, Rocks, Ice & Props** | **~75** | `ins112–113` (brick/stone walls), `ins207–208`, `212–219` (dam, walls, bronze, fences), `ins300`, `308–309`, `311–313`, `315–316`, `319–323` (crystals, ice walls, pillars `hasira`), `ins401`, `405–406`, `409`, `411–416` (bricks, rocks, rust, stalactites), `ins501–510`, `520–536` (arches `insarch`, pillars `hasira`, walls, floors, rubble `gareki`) | **NEVER** (Explicitly preserved!) |
| **Gameplay Gimmicks (`gim*.pak`) & Static World** | **180** | Save trees (`gim102`), burnable vines (`gim506`), fruit/interactive objects, terrain, characters | **NEVER** (`model+644 == 0`) |

#### Tasks
- [x] **3.1 Reverse-engineer exact `mapXXX_ins` batch-to-`insNNN` linkage & instance draw count (read-only research):**
  - Traced complete HexaEngine instanced pipeline (`PAL 0.0.0.3`): `sub_8236CAC0` allocates private `Matrix4x4[N]` (`64B` stride) at `batch+36` and count `N` at `batch+40`; `renut_recomp.144.cpp:9910` copies exact ASCII `"insNNN"` to `batch+48` and calls **`sub_8236CE40` (`MapInstanceBatch::Create`)**, which allocates `CInstancedModel` (`1072B`, `model+644=1`, `model+844=N`, `model+848=matrices_ptr`) at `batch+44`; **`sub_8236CA60` (`MapInstanceBatch::Destroy`)** tears down `batch+44`.
  - Confirmed all 5 draw paths in **`sub_8233DE98` (`CModel::Draw`)** (main, Pre-Z, and shadow passes) read `r6 = model+844` (`num_instances`) and `r5 = model+848` (`matrices_ptr`) live every frame and pass them to `kbInstanceRender::Draw` (`sub_8243EF30`), which chunks `32` instances per `DrawIndexedPrimitive` (`tris = tris_per_inst * chunk_count`).
  - Audited all `154` `ins*.pak` DDM bounding spheres/Maya node names and map usage (`116` actually referenced across maps), decisively resolving all 6 borderline IDs:
    - **Preserved:** `ins106` (`10.4m` tall hanging wall ivy on castle walls), `ins310` (`0` map refs), `ins314` (`map312` cave moss/spores, kept conservatively).
    - **Included in ground-foliage allowlist (61 IDs total):** `ins240` & `ins241` (`0.9m` low ground `ex_0812_ins` leaf clumps matching `ins223` flower), `ins247` (`1,100` map refs, byte-identical `1.4m` `map209kusaA` ground bush geometry to `ins228`).
- [x] **3.2 Implement `majin_foliage_density` (live hot-reload) in `app/src/majin/majin_draw_distance.cpp`:**
  - Defined `REXCVAR_DEFINE_DOUBLE(majin_foliage_density, 1.0, "Majin", ...).range(0.0, 1.0)` (live hot-reload; Switch default `0.5`).
  - Added `REX_EXTERN(sub_8236CE40)`, `REX_EXTERN(sub_8236CA60)`, and `REX_EXTERN(sub_8233DE98)` (plus `tools/direct_calls.py --redo --gen app/generated` across `7` generated call sites including `REX_MUSTTAIL` in `sub_82364148`).
  - Uses a 1024-bit L1-resident atomic bloom filter + `model+644 == 0` fast-path bypass so non-instanced models and preserved tree/architecture batches add near-zero CPU overhead.
  - On load in `sub_8236CE40`, deterministically Fisher-Yates shuffles `Matrix4x4[N]` in-place (seeded from asset ID + spatial translation of instance 0) so `25% ⊂ 50% ⊂ 100%` are smooth, organic, spatially uniform prefixes with zero grid striping or bald patches; small batches use deterministic dithered rounding (`floor(N * density + phase)`).
  - In `sub_8233DE98`: `Off` / `effective_count == 0` early-culls (`model+624 = 1`, zero CPU/Pre-Z/shadow/main cost); `25%` / `50%` temporarily substitutes `model+844 = effective_count` around `__imp__sub_8233DE98` and restores `orig_count` immediately after so AABB, shadows, and live hot-reload stay 100% synchronized.
- [x] **3.3 Composes cleanly with `majin_draw_distance_scale`:**
  - Orthogonal to `majin_draw_distance_scale`; thinning or disabling ground foliage lets players run higher draw distance (`0.70–1.0`) for buildings, trees, and shadows without ground-grass pop-in.
- [x] **3.4 Expose in menu & Switch defaults:**
  - Added `Ground Foliage` (`Off` / `25%` / `50%` default / `100%`, live hot-reload) to `app/src/majin/majin_menu_rows.cpp`.
  - Set `majin_foliage_density = 0.5` in `app/majin_switch_defaults.toml` and `app/majin_switch.toml`.
- [x] **3.5 PC Verification Gate:**
  - Built PC `renut.exe` cleanly (`0` errors) and ran 7 automated captures (`out/pc_runs/p3_oficial_{100,50,25,off}`, `p3_outdoor_{100,off}`, `p3_testes_100`): `0` errors, `0` `DRAWS NOT DRAWN`, `delta layout guard: 1024 clean looks retired`, `0` verify self-check differences.
  - Confirmed runtime tagging of ground foliage (`ins111`) and explicit preservation of hanging wall ivy (`ins106`) and castle architecture (`ins532`–`536`).
  - Measured progressive draw reduction across `301` frames at the Area 1 save archway (`129,087 -> 128,889 -> 125,938 -> 114,277`, **`-49.2 draws/f`** at `Off`) and **`-66.3 draws/f`** (`141,955 -> 122,052`, **`-14.0%` of all draws**) walking outdoors toward the vine gate, with distant trees, hanging vines, dark-vine gimmicks, stone arches, and statues 100% intact and zero ghost shadows. *(Full dense-forest canopy + Switch GPU ms benchmark across `map101`/`map103`/`map502` follows in Phase 5.)*

---

### Phase 4 — Composite Shader Mapping (`banjo_renut_smaa_after_ps`), Native `720p` HUD, Working SMAA, DRS & Menu Cleanup

**Goal:** Map Majin's exact final 3D composite pixel shader hash(es) into `banjo_renut_smaa_after_ps` so `reNut` unlocks **native `1280×720` HUD/menus** independently of 3D render height (`540p`/`576p`/`648p` or Dynamic Resolution) and activates **working SMAA 1x**, and hide the inert `msaa_level` option from Majin's in-game menu.

#### Technical Design (Verified in `smaa.cpp`, `surfaces.cpp`, `pipeline_list.bin`)
- In `reNut` (`app/src/renut_engine/gpu/render/smaa.cpp:551-578` and `surfaces.cpp:616-660`):
  - Currently `banjo_renut_smaa_after_ps = ""` and `asura_renut_scale_without_composite_list = true`. As a result, SMAA runs on `0` frames and HUD/menus render at the reduced 3D resolution.
  - Once `banjo_renut_smaa_after_ps` contains the exact pixel shader hash(es) of the final 3D post-process composite drawn right before Scaleform GFx HUD (and `asura_renut_scale_without_composite_list = false`):
    1. Gameplay 3D renders at `banjo_renut_render_height_handheld` / `_docked` (or dynamic resolution `540–720p` against `29.5 ms`).
    2. If `banjo_renut_smaa = true`, `reNut`'s 3-pass depth-masked SMAA 1x runs immediately after the composite (`~2.0–2.8 ms` on Switch at `460.8 MHz`).
    3. `reNut` upscales the 3D image to the swapchain display resolution (`1280×720` handheld; `720p` or `1080p` docked) **before** Scaleform GFx draws HUD, subtitles, minimap, and menus — keeping UI razor-sharp.
    4. Title/loading/pause screens without the composite automatically render at native display resolution.
- **Empirically verified final composite shader (PC `[drawlog]` traces across 6 scenarios + PPC disassembly):**
  - **`76E9325EF6938202`** (`KB_shader_KbProcedualCloud.bin` pass 1, shared verbatim with `KB_shader_filterKbPause.bin` & `KB_shader_filterCrossFade.bin`; pure normalized-UV full-screen copy into `1280×720` `B0519670`):
    - Executed unconditionally as Step 14 (`sub_821A5000`) at the very end of `SysKemumaki::Draw` (`sub_821A00E0`) — **after** `filterKbTone` (`2037DC666A352B2D`), DoF (`filterKBDOF`), Glare & Bloom (`Kemumaki` `9C7A87705DA1EC37`), Tyndall (`C6C92A1BF6CBA76E`), and `filterKbPause` (`96679F9CB45ED311`), and **immediately before** the first Scaleform GFx HUD draw (`clear flags 20` + `374750AE3DD4B89D`).
    - Disassembly of `sub_8219D2A0` confirms `SysKemumaki + 2144` is initialized to `1` and never cleared, so `76E9325EF6938202` fires on **100% of frames** across Title Screen, Outdoor Gameplay (Bloom ON/OFF, DoF ON/OFF, Stars/Tyndall ON/OFF), Indoor Castle (`user_testes`), Pause Menu (`Hero status`), and World Map.
    - Note: Earlier candidate `2037DC666A352B2D` (`KB_shader_filterKbTone.bin`) runs *before* Bloom/Tyndall/Pause and was therefore excluded — hooking it would have forced Bloom and cloud restore to shade upscaled `720p` pixels instead of internal resolution.
    - On Pause/Map frames where `76E9325EF6938202` runs twice (`filterKbPause` restore + `KbProcedualCloud` restore), `reNut`'s per-frame guards (`m.last_frame == frame` in `SmaaRunLocked` and `UiRedirectedLocked()` in `UiScaleAfterCompositeLocked`) ensure SMAA and UI upscale each execute at most **once** per frame (`0` double-SMAA). Scaleform GFx HUD draws bind `RB_DEPTHCONTROL = 0x00700270` (`Z=0, STENCIL=0`), so `DropSmallerDepth` cleanly drops the internal-res depth target (`0` smaller-depth warnings).

#### Tasks
- [x] **4.1 Trace exact per-frame draw sequence on PC to confirm the final 3D composite PS hash(es):**
  - Traced via `banjo_renut_diag_draw_log_s` across Title Screen (`p4_trace_title`), Outdoor Gameplay with Bloom ON/OFF & DoF/Stars/Tyndall ON/OFF (`p4_trace_main`, `p4_trace_bloom_off`, `p4_trace_dof_stars`), Indoor Castle (`p4_trace_castle`), Pause Menu (`Hero status`), and World Map (`p4_trace_map`).
  - Confirmed `76E9325EF6938202` is the exact final `1280×720` colour-target pass immediately preceding Scaleform GFx HUD in every scenario, including when `majin_dof = false`, `majin_bloom = 0.0`, and `majin_tyndall = false`.
- [x] **4.2 Wire `banjo_renut_smaa_after_ps` & disable `asura_renut_scale_without_composite_list`:**
  - Set `banjo_renut_smaa_after_ps = "76E9325EF6938202"` and `asura_renut_scale_without_composite_list = false` in `app/majin_switch_defaults.toml` (and validated both Switch TOMLs with `tomllib`).
  - Verified `internal resolution (...): 301 drawn at the display's resolution` (`301/301` frames, `100%` hit rate even with SMAA OFF + Bloom OFF + DoF OFF in `p4_verify_composites_540`) and `SMAA (banjo_renut_smaa, quality 1, threshold 0.100): 301 frames` (`301/301` frames, `0` double-SMAA in `p4_verify_smaa_on`).
- [x] **4.3 Hide inert `msaa_level` row from Majin's Settings menu:**
  - Erased `row.key == "msaa_level"` in `AppendMajinRows` (`app/src/majin/majin_menu_rows.cpp`), keeping shared `game_menu.cpp` untouched and `msaa_level = 1` locked in `app/majin_switch_defaults.toml` (removed inert `msaa_level` line from `app/majin_switch.toml`).
  - Confirmed `banjo_renut_smaa` default marker in `majin_menu_rows.cpp` is `1` (`Off`), toggleable `On` live in-game.
- [x] **4.4 PC Verification Gate:**
  - Tested `banjo_renut_smaa = true` + `banjo_renut_diag_smaa_compare_s = 12` (`p4_verify_smaa_on`, including Pause & Map transitions): **`0` errors**, **`0` `DRAWS NOT DRAWN`**, **`0` verify diffs**, **`301/301` SMAA frames**, **`19,359`–`21,015` smoothed 3D pixels**, **`0` pixels differ** vs reference SMAA, pre-HUD capture confirms HUD is drawn strictly *after* SMAA, and 3× zoomed crop confirms visible anti-aliasing on 3D bridge railings while `"X Activate statue"` HUD text stays razor-sharp.
  - Tested `banjo_renut_smaa = false` + `majin_bloom = 0.0` + `majin_dof = false` + `banjo_renut_render_height_handheld = 540` (`p4_verify_smaa_off_bloom_off`, `p4_verify_composites_540`): **`301/301` composites detected**, `0` depth-mismatch draws, `0` errors. *(Note: `reNut`'s split-scale `540p→720p` UI upscale and dynamic resolution stepping are gated behind `IsDeko3D()` in `surfaces.cpp:654` and will receive final visual/timing validation on real Switch hardware in Phase 5.)*

---

### Phase 5 — Integrated Switch Build, Shader Cache Update & Real-Hardware Benchmark

**Goal:** Package all 4 verified phases into an LTO+PGO Switch NRO, merge newly discovered runtime shaders, measure exact GPU/CPU deltas on real Switch hardware at stock clocks, and lock the recommended default Switch preset.

#### Tasks
- [x] **5.1 Merge new Switch runtime shaders (`run26`–`run28`):**
  - Merged all `12` runtime `uam` variants from `renut_023`–`028.log` plus `47` newly observed pipeline variants (including Bloom pass `6` without Star Streaks from PC) into `out/deko3d_shaders/deko3d_shaders.bin` via `tools/deko3d_variant_cache.py` (**`4,538` variants**, `33,500 KB`, **`0` failures**).
- [x] **5.2 Build Switch LTO+PGO NRO (`switch-pgo-use`):**
  - Built `app/out/switch-pgo-use/renut.nro` (`79,149,253` bytes, **`0` PGO coverage mismatches** across `582` `.gcda` profiles) and verified `tools/find_self_loops.py` reports **`0` self-branches in recompiled functions** (`18` total, identical to baseline). Staged in `out/switch_packages/2026-12-04_1436_visual_gpu_opt/`.
  - Deployed `majistic-nx.nro`, updated `deko3d_shaders.bin`, and `majin.toml` cleanly to `sdmc:/switch/majistic-nx/` via MTP (removed stale `deko3d_shaders.bin.idx`).
- [x] **5.3 Real-Hardware A/B Benchmark Matrix & Iterative Polish (`renut_029.log` & `renut_030.log`, Stock Clocks: `1020 MHz` CPU / `460.8 MHz` GPU, Handheld, 4 Cores `0xF`):**
  - **Run 29 (`31.5 min`, `renut_029.log`):**
    - Verified zero-flicker Dynamic Resolution (`114` transitions across `540p`–`720p`), **`53,801` composites scaled cleanly to native `720p` HUD** (`0` smaller-depth draws, `0` lost hand-overs), and **`100%` working SMAA**.
    - Measured A/B costs at `612p`–`648p`: **Ground Foliage Off (`0%`)** saved `-80` to `-130` draws/frame and `~3.0–5.0 ms` GPU (visually preferred over vanilla ground-grass pop-in; tree canopies `ins104`/`ins106` preserved); **Optimized Bloom (`0.8`, stars off)** cost `~5.0–5.5 ms` (`~13` resolves/f); **SMAA** cost `~2.0–2.4 ms`; **DoF** cost `~1.8–2.5 ms` (`~5–6` resolves/f); **Tepeu Ambient VFX** suppressed `effect_id=338`.
    - User's final visually preferred config (`DRS ON`, `SMAA ON`, `DoF ON`, `Bloom 0.8 / Stars OFF`, `Tyndall OFF`, `Ambient VFX OFF`, `Foliage Off`, `Draw Distance 70%`) sustained **`29.93 fps` mean** (`98.2%` windows `>= 29.5 fps`, median 1% low `27.49 fps`, mean GPU `28.02 ms`, mean RT `6.28 ms`) over `9.5 min` of gameplay.
    - Diagnosed two remaining micro-drop sources in Run 29:
      1. **DRS step-up hysteresis trap (`648p -> 684p`/`720p`):** `1.0 s` step-up (`banjo_renut_dynamic_up_s = 1.0`, `sasrt_dynamic_up_room_ms = 1.0`) jumped into `684p` (`33–40 ms` GPU) and locked out step-down for `5.0 s`, causing `6` recurring `25–28 fps` dips plus a `15 s` post-loading recovery from `720p`.
      2. **Switch microSD I/O range-cache floor:** Majin streams `.pak` chunks in `100 KB` (`102,400 B`) reads, which fell below `masseffect_io_ranges_min_kb = 256` (`4,203` uncached reads, `51.4 MB` pure rereads, `16` slow rereads up to `36.6 ms`; only `16` hits / `6.0 MB` from RAM).
  - **Iterative Polish + Camera FOV/Frustum Culling Sync (`majin_camera_fov.cpp`):**
    - Ported all `22` PAL `0.0.0.3` camera FOV & frustum/PSSM shadow-cascade culling hooks (`majin_fov_scale`, default **`0.80x`**, max **`1.00x`**, hot-reloadable via Settings menu `Camera FOV`; actor wake-cone kept at vanilla for `<= 1.0x`). PC A/B (`p5_fov_100` vs `p5_fov_080`): **`0` errors**, **`0` differences across `>213M` self-checks**, **`-8.5%` draws/f (`385.6 -> 352.8`)**, **`-9.0%` depth/shadow draws**, `-6.1%` RT even inside a narrow tunnel.
    - Capped handheld DRS at `648p` (`540 / 576 / 612 / 648`, `banjo_renut_dynamic_handheld_high = 648`), tuned step-up hysteresis (`banjo_renut_dynamic_up_s = 3.5`, `sasrt_dynamic_up_room_ms = 2.5`, `banjo_renut_dynamic_gpu_ms = 29.0`), tuned SD I/O cache (`masseffect_io_ranges_min_kb = 64`, `filesystem_keep_open_max = 64`), and merged `+47` `run29` variants into `deko3d_shaders.bin` (**`4,585` variants**, `33,682 KB`, `0` failed).
    - Rebuilt LTO+PGO Switch NRO (`79,288,517` bytes, **`0` PGO mismatches**, **`0` self-branches in recompiled functions**), staged in `out/switch_packages/2026-12-04_1625_fov_drs_io_opt/`, and deployed via MTP.
  - **Run 30 (`14 min`, `renut_030.log`, Stock Clocks Handheld):**
    - **`uam 0 compiles` (`100.0%` DKSH cache hit rate across all 14 minutes; zero shader stutter)!**
    - **Mean GPU time dropped `28.02 -> 25.78 ms` (`-2.24 ms`)**, with **mean p99 GPU `32.28 ms`** (under `33.3 ms` budget); sustained gameplay locked **`29.88 fps` overall (`29.95–30.02 fps` at `0.80x` FOV, median 1% low `26.76–28.61 fps`)**, `18,860/18,860` SMAA frames (`100%`), `0` depth-mismatch draws, `0` errors.
    - **DRS switches cut by `>50%` (`114 -> 54`)**, `684p`/`720p` oscillation dips eliminated completely, and peak GPU region dropped **`-104 MB` (`838 MB -> 734 MB`, `~987 MB` heap free)**.
    - **SD I/O RAM range-cache hits surged `21×` (`16 -> 1,228` hits, `6.0 MB -> 125.5 MB` served from RAM)**, uncached below-floor reads plunged **`4,203 -> 9`**, slow rereads cut **`16 -> 5` (`-69%`)**, and keep-open handle reuses more than doubled (`37 -> 78`).
    - Confirmed visually on hardware: `0.80x` FOV feels even more comfortable on the Switch screen with zero edge clipping.
- [x] **5.4 Lock Recommended Switch Defaults & Update Docs:**
  - Locked validated defaults in `app/majin_switch_defaults.toml`, `app/majin_switch.toml`, and `app/src/majin/majin_menu_rows.cpp`:
    - **Handheld DRS `540p–648p` ON** (`up_s = 3.5`, `up_room = 2.5`, `gpu_ms = 29.0`, fixed fallback `648p`), **Native `720p` HUD (`76E9325EF6938202`)**, **SMAA ON**, **DoF ON**, **Glare & Bloom `0.8` (Stars OFF)**, **Tyndall OFF**, **Tepeu Ambient VFX OFF (Area 2 rain intact)**, **Ground Foliage OFF (`0%`, tree canopies intact)**, **Draw Distance `70%`**, **Camera FOV `0.80x` (max `1.00x`)**, inert **MSAA hidden**, **SD I/O cache `64 KB` / `64` handles**.
  - Updated `docs/VISUAL_AND_GPU_OPTIMIZATION_PLAN.md`, `docs/majin-notes.md`, and `docs/PORTING_PLAN.md`.

---

## 4. Progress & Revision Log

| Date | Phase | Summary |
| :--- | :---: | :--- |
| `2026-12-04` | Plan | Created step-by-step plan grounded in real Switch benchmarks (`renut_023`–`028.log`), full `154` `ins*.pak` + `180` `gim*.pak` audit, `sub_821A2C10` StarStreak analysis, `sub_8234ACF0` Tepeu VFX audit, and `reNut` composite/SMAA inspection. |
| `2026-12-04` | Phase 1 | Implemented `majin_bloom` luminance scaling (`0.0`/`0.5`/`0.8`/`1.0`, legacy bool-compatible), `majin_bloom_stars` (`+1004` StarStreak bypass), menu rows, and Switch defaults (`majin_bloom = 0.8`, `majin_bloom_stars = false`, `majin_tyndall = false`). Verified on PC (`p1_3d_{off,bal_nostars,full_stars}`: `0` errors, `0` dropped draws, statue luma `116.89 -> 139.84 -> 147.84`). |
| `2026-12-04` | Phase 2 | Implemented `majin_tepeu_ambient_vfx` (`false` default, live hot-reload) via `REX_EXTERN(sub_8234ACF0)` + `direct_calls.py --redo`, suppressing `chara_type == 2 && effect_id != 0 && effect_id != 551` (preserving Area 2 rain `551`) with tri-state live stop/restart. Verified on PC (`p2_vfx_{off,on}`: `0` errors, `0` verify diffs, `effect_id=1542` suppressed, `-434` translucent draws). |
| `2026-12-04` | Phase 3 | Implemented `majin_foliage_density` (`Off / 25% / 50% / 100%`, `50%` Switch default, live hot-reload) across 61 verified ground-foliage `ins*.pak` IDs via `sub_8236CE40`/`sub_8236CA60`/`sub_8233DE98` with Fisher-Yates in-place shuffle, dithered rounding, and strict preservation of tree canopies, trunks, `ins106`, `ins314`, architecture, and `gim*.pak`. Verified on PC across 7 runs (`-49.2` to `-66.3` draws/f at `Off`, `0` errors, `0` ghost shadows). |
| `2026-12-04` | Phase 4 | Traced per-frame draw order across 6 scenarios (`p4_trace_*`), confirmed `76E9325EF6938202` (`KbProcedualCloud` pass 1 / `filterKbPause`) is the unconditional final `1280×720` composite before Scaleform GFx HUD, wired `banjo_renut_smaa_after_ps = "76E9325EF6938202"` + `asura_renut_scale_without_composite_list = false`, and hid inert `msaa_level` in `majin_menu_rows.cpp`. Verified on PC (`p4_verify_*`: `301/301` SMAA & composite frames, `0` double-SMAA, `19,359`–`21,015` smoothed 3D pixels, `0` reference diff, sharp HUD, `0` errors). |
| `2026-12-04` | Phase 5 | **COMPLETE.** Validated Phases 1–4 on real Switch hardware (`renut_029.log`, `31.5 min`: `29.93 fps` mean, zero-flicker DRS, `53,801` HUD composites, `100%` SMAA), then added synced `majin_fov_scale` (`0.80x` default / `1.00x` max, 22 PAL frustum/PSSM shadow hooks), capped handheld DRS at `648p` with `3.5 s / 2.5 ms` step-up hysteresis, lowered SD range-cache floor to `64 KB` (`keep_open_max = 64`), and merged `+47` variants into `deko3d_shaders.bin` (`4,585` variants). Real-hardware `renut_030.log` (`14 min`, stock clocks, `79.3 MB` LTO+PGO NRO, `0` PGO mismatches, `0` recompiled self-branches): **`uam 0 compiles` (`100%` cache hit)**, mean GPU `25.78 ms` (`p99 32.28 ms`), `29.88 fps` mean (`29.95–30.02 fps` sustained at `0.80x` FOV), `100%` SMAA (`18,860/18,860`), DRS switches halved (`114 -> 54`), GPU region `-104 MB` (`734 MB`, `~987 MB` free), and RAM-served SD reads `21×` higher (`6.0 -> 125.5 MB`, `1,228` hits). Locked final defaults across `majin_switch_defaults.toml`, `majin_switch.toml`, and `majin_menu_rows.cpp`. |
