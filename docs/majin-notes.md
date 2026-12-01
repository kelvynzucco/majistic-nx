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
