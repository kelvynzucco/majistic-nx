// SPDX-License-Identifier: GPL-3.0-only
// majistic-nx: SysKemumaki Post-Effect Switches for Nintendo Switch (PAL 0.0.0.3).
// Adapted from majistic-recomp (post_effects.cpp).
//
// SysKemumaki (sub_821A00E0) checks each effect's enabled flag before running its
// full-screen EDRAM resolve and multi-pass blur/composite shaders:
//   +0x448 (1096(r28)): Depth of Field (sub_821A4028)
//   +0x3A4 ( 932(r28)): Glare & Bloom  (sub_821A2C10)
//   +0x4C4 (1220(r28)): Tyndall sun god-rays (sub_821A26C8)
//   +0x5A4 (1444(r28)): Pause / map transition distortion (sub_821A5F98)
//
// Gating each flag inside sub_821A00E0 skips both the EDRAM resolve and the pass itself.

#include "../generated/renut_pch.h"
#include "../title_midasm_hooks.h"

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

REXCVAR_DEFINE_BOOL(majin_dof, true, "Majin",
                    "Depth of Field post-processing pass (disabled by default on Switch for GPU relief)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

// Glare and specular bloom intensity (0.0 = off, 0.80 = balanced default, 1.0 = vanilla, up to 2.0).
// Accepts both legacy booleans ("true" -> 0.80, "false" -> 0.0) and float values ("0.0".."2.0").
double& FLAGS_majin_bloom_storage_() {
  static double storage = 0.80;
  return storage;
}
static auto _cvar_reg_majin_bloom = ::rex::cvar::FlagRegistrar({
    "majin_bloom",
    ::rex::cvar::FlagType::Double,
    "Majin",
    "Glare and specular bloom intensity (0.0 = off, 0.5 = low, 0.8 = balanced, 1.0 = vanilla, up to 2.0)",
    [](std::string_view v) {
      if (v == "true" || v == "yes" || v == "on") {
        FLAGS_majin_bloom_storage_() = 0.80;
        return true;
      }
      if (v == "false" || v == "no" || v == "off") {
        FLAGS_majin_bloom_storage_() = 0.0;
        return true;
      }
      double val = 0.80;
      if (!::rex::cvar::ParseDouble(v, val) || !std::isfinite(val)) {
        return false;
      }
      FLAGS_majin_bloom_storage_() = std::clamp(val, 0.0, 2.0);
      return true;
    },
    []() { return std::to_string(FLAGS_majin_bloom_storage_()); },
    [](std::string_view) {},
    ::rex::cvar::Lifecycle::kHotReload,
    {},
    "0.800000",
    false});

REXCVAR_DEFINE_BOOL(majin_bloom_stars, false, "Majin",
                    "Star-streak directional glare passes inside SysKemumaki bloom (Off skips 12-18 GPU passes and uses native soft bloom)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(majin_tyndall, false, "Majin",
                    "Full-screen volumetric sun god-rays filter (filterTyndall360)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(majin_pause_distortion, true, "Majin",
                    "Screen wave distortion effect behind pause and map menus")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(majin_tepeu_ambient_vfx, false, "Majin",
                    "Area-specific ambient dust, smoke, ash, and heat-haze particles attached to Tepeu (excludes Area 2 rain)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

void Majin_DofEnabled(PPCRegister& r11) {
  if (!REXCVAR_GET(majin_dof)) {
    r11.u64 = 0;
  }
}

void Majin_BloomEnabled(PPCRegister& r11) {
  if (REXCVAR_GET(majin_bloom) <= 0.001) {
    r11.u64 = 0;
  }
}

void Majin_TyndallEnabled(PPCRegister& r11) {
  if (!REXCVAR_GET(majin_tyndall)) {
    r11.u64 = 0;
  }
}

void Majin_PauseDistortionEnabled(PPCRegister& f0) {
  if (!REXCVAR_GET(majin_pause_distortion)) {
    f0.f64 = 0.0;
  }
}

// Safety guards on direct pass entries (PAL 0.0.0.3):
REX_EXTERN(__imp__sub_821A4028);
REX_EXTERN(sub_821A4028) {
  if (!REXCVAR_GET(majin_dof)) {
    return;
  }
  __imp__sub_821A4028(ctx, base);
}

// SysKemumaki Glare & Specular Bloom pass (sub_821A2C10, PAL 0.0.0.3):
// - When majin_bloom <= 0.001: skips execution completely (also gated via Majin_BloomEnabled).
// - When !majin_bloom_stars: zeroes +1004 (_starEnable) for the call, skipping sub_821A3548
//   (12-18 directional streak passes) and switching the native composite from pass 7 to pass 6
//   (Scene + Gaussian Bloom only), then restores +1004 immediately after.
// - When majin_bloom != 1.0: scales only luminance weights (+984, +988, +1008) while preserving
//   exact native thresholds (+980, +992) and Gaussian sigma (+996), restoring all fields after.
REX_EXTERN(__imp__sub_821A2C10);
REX_EXTERN(sub_821A2C10) {
  const float raw_intensity = static_cast<float>(REXCVAR_GET(majin_bloom));
  const float intensity = (std::isfinite(raw_intensity) && raw_intensity >= 0.0f)
                              ? std::min(raw_intensity, 2.0f)
                              : 1.0f;
  if (intensity <= 0.001f) {
    return;
  }

  const uint32_t sys_ptr = ctx.r3.u32;
  if (sys_ptr < 0x10000u || sys_ptr >= 0xF0000000u) {
    __imp__sub_821A2C10(ctx, base);
    return;
  }

  const bool stars_enabled = REXCVAR_GET(majin_bloom_stars);
  const uint32_t orig_1004 = REX_LOAD_U32(sys_ptr + 1004);
  const bool force_stars_off = !stars_enabled && (orig_1004 != 0u);
  if (force_stars_off) {
    REX_STORE_U32(sys_ptr + 1004, 0u);
  }

  if (std::abs(intensity - 1.0f) > 0.0005f) {
    constexpr float kMaxLuminancePct = 1000.0f;

    const uint32_t orig_984 = REX_LOAD_U32(sys_ptr + 984);
    const uint32_t orig_988 = REX_LOAD_U32(sys_ptr + 988);
    const uint32_t orig_1000 = REX_LOAD_U32(sys_ptr + 1000);
    const uint32_t orig_1008 = REX_LOAD_U32(sys_ptr + 1008);

    const float struct_star_lum = std::bit_cast<float>(orig_1008);
    const bool scale_star = stars_enabled && std::isfinite(struct_star_lum) && struct_star_lum > 0.0f;
    if (scale_star) {
      const float new_1008 = std::clamp(struct_star_lum * intensity, 0.0f, kMaxLuminancePct);
      REX_STORE_U32(sys_ptr + 1008, std::bit_cast<uint32_t>(new_1008));
    }

    if (orig_1000 != 0u) {
      // Static ROM preset mode: preserve exact PAL 0.0.0.3 ROM thresholds and Gaussian dispersion,
      // and scale only glare/bloom luminances into dynamic percentage units.
      const uint32_t orig_980 = REX_LOAD_U32(sys_ptr + 980);
      const uint32_t orig_992 = REX_LOAD_U32(sys_ptr + 992);
      const uint32_t orig_996 = REX_LOAD_U32(sys_ptr + 996);

      const uint32_t u_rom_thresh = REX_LOAD_U32(0x820E2BA0u + 956u);       // 0.75f
      const uint32_t u_rom_glare_lum = REX_LOAD_U32(0x820E2BA0u + 512u);    // 0.40f
      const uint32_t u_rom_bloom_lum = REX_LOAD_U32(0x820E2BA0u + 608u);    // 0.70f
      const uint32_t u_rom_bloom_thresh = REX_LOAD_U32(0x820D8E8Cu);        // 0.10f
      const uint32_t u_rom_pct_scale = REX_LOAD_U32(0x820D8EB4u);           // 0.01f
      const uint32_t u_rom_gauss_disp = REX_LOAD_U32(0x820E2BA0u + 272u);   // 16.0f

      const float rom_glare_lum = std::bit_cast<float>(u_rom_glare_lum);
      const float rom_bloom_lum = std::bit_cast<float>(u_rom_bloom_lum);
      const float raw_pct_scale = std::bit_cast<float>(u_rom_pct_scale);
      const float pct_scale = (std::isfinite(raw_pct_scale) && raw_pct_scale > 0.0f) ? raw_pct_scale : 0.01f;

      const float new_984 = (std::isfinite(rom_glare_lum) && rom_glare_lum > 0.0f)
                                ? std::clamp((rom_glare_lum / pct_scale) * intensity, 0.0f, kMaxLuminancePct)
                                : 0.0f;
      const float new_988 = (std::isfinite(rom_bloom_lum) && rom_bloom_lum > 0.0f)
                                ? std::clamp((rom_bloom_lum / pct_scale) * intensity, 0.0f, kMaxLuminancePct)
                                : 0.0f;

      REX_STORE_U32(sys_ptr + 980, u_rom_thresh);
      REX_STORE_U32(sys_ptr + 984, std::bit_cast<uint32_t>(new_984));
      REX_STORE_U32(sys_ptr + 988, std::bit_cast<uint32_t>(new_988));
      REX_STORE_U32(sys_ptr + 992, u_rom_bloom_thresh);
      REX_STORE_U32(sys_ptr + 996, u_rom_gauss_disp);
      REX_STORE_U32(sys_ptr + 1000, 0u);

      __imp__sub_821A2C10(ctx, base);

      REX_STORE_U32(sys_ptr + 980, orig_980);
      REX_STORE_U32(sys_ptr + 984, orig_984);
      REX_STORE_U32(sys_ptr + 988, orig_988);
      REX_STORE_U32(sys_ptr + 992, orig_992);
      REX_STORE_U32(sys_ptr + 996, orig_996);
      REX_STORE_U32(sys_ptr + 1000, orig_1000);
    } else {
      // Dynamic (.epm) mode: +984 and +988 are already in 0..100+ percentage units.
      const float struct_glare_lum = std::bit_cast<float>(orig_984);
      const float struct_bloom_lum = std::bit_cast<float>(orig_988);
      const bool scale_glare = std::isfinite(struct_glare_lum) && struct_glare_lum > 0.0f;
      const bool scale_bloom = std::isfinite(struct_bloom_lum) && struct_bloom_lum > 0.0f;

      if (scale_glare) {
        const float new_984 = std::clamp(struct_glare_lum * intensity, 0.0f, kMaxLuminancePct);
        REX_STORE_U32(sys_ptr + 984, std::bit_cast<uint32_t>(new_984));
      }
      if (scale_bloom) {
        const float new_988 = std::clamp(struct_bloom_lum * intensity, 0.0f, kMaxLuminancePct);
        REX_STORE_U32(sys_ptr + 988, std::bit_cast<uint32_t>(new_988));
      }

      __imp__sub_821A2C10(ctx, base);

      if (scale_glare) {
        REX_STORE_U32(sys_ptr + 984, orig_984);
      }
      if (scale_bloom) {
        REX_STORE_U32(sys_ptr + 988, orig_988);
      }
    }

    if (scale_star) {
      REX_STORE_U32(sys_ptr + 1008, orig_1008);
    }
    if (force_stars_off) {
      REX_STORE_U32(sys_ptr + 1004, orig_1004);
    }
    return;
  }

  __imp__sub_821A2C10(ctx, base);

  if (force_stars_off) {
    REX_STORE_U32(sys_ptr + 1004, orig_1004);
  }
}

REX_EXTERN(__imp__sub_821A26C8);
REX_EXTERN(sub_821A26C8) {
  if (!REXCVAR_GET(majin_tyndall)) {
    return;
  }
  __imp__sub_821A26C8(ctx, base);
}

// TKemumakiPause (sub_821A5F98): when enabled, zeroes 1520(r3) (pauseSurfaceParam2.w)
// to prevent a zeroed PauseTexNormal from shifting UVs and melting top/left borders.
REX_EXTERN(__imp__sub_821A5F98);
REX_EXTERN(sub_821A5F98) {
  if (!REXCVAR_GET(majin_pause_distortion)) {
    return;
  }
  if (ctx.r3.u32 >= 0x10000u && ctx.r3.u32 < 0xF0000000u) {
    REX_STORE_U32(ctx.r3.u32 + 1520, 0);
  }
  __imp__sub_821A5F98(ctx, base);
}

// Intercepts TaskEventHitEffect slot updater (PAL 0.0.0.3 sub_8234ACF0, called in a 5-slot
// loop by sub_8234AC00). Filters area-specific ambient dust/smoke/ash/embers/heat-haze VFX
// attached directly to Tepeu (chara_type == 2), while explicitly excluding Area 2 rain
// (effect_id == 551) and taskRainManager so rain, wet surfaces, and lens droplets stay intact.
// Supports live hot-reload toggling in both directions without leaking VFX handles:
// - When switched OFF while active (slot+36 != 0), temporarily invokes the native stop branch
//   (loc_8234B1F8: trig=1, mode=2, timeMode=2, inside=1) so the game cleanly stops active
//   handles on the same frame and clears slot+36.
// - When switched back ON while inside an edge-triggered volume (slot+20 == 0), temporarily
//   pulses task+428 (justEntered) for 250 ms so particles restart immediately.
namespace {
std::atomic<int> g_prev_tepeu_vfx_enabled{-1};  // -1 = uninitialized, 0 = off, 1 = on
std::atomic<int64_t> g_tepeu_vfx_reenable_until_ms{0};
std::atomic<uint32_t> g_last_logged_suppressed_effect{0};
std::atomic<bool> g_logged_rain_preserved{false};

int64_t NowSteadyMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}
}  // namespace

REX_EXTERN(__imp__sub_8234ACF0);
REX_EXTERN(sub_8234ACF0) {
  const uint32_t task = ctx.r3.u32;
  const uint32_t slot = ctx.r4.u32;
  if (task < 0x10000u || task >= 0xF0000000u || slot < 0x10000u || slot >= 0xF0000000u) {
    __imp__sub_8234ACF0(ctx, base);
    return;
  }

  const uint32_t effect_id = REX_LOAD_U32(slot + 8) & 0xFFFFu;
  const uint32_t chara_type = REX_LOAD_U32(slot + 12);
  // Only filter player-attached (Kobito/Tepeu) ambient particles; keep Area 2 rain (551) untouched.
  if (chara_type != 2u || effect_id == 0u || effect_id == 551u) {
    if (chara_type == 2u && effect_id == 551u &&
        !g_logged_rain_preserved.exchange(true, std::memory_order_relaxed)) {
      REXLOG_INFO("[Majin VFX] preserved Area 2 rain effect_id=551 on Tepeu");
    }
    __imp__sub_8234ACF0(ctx, base);
    return;
  }

  const bool enabled = REXCVAR_GET(majin_tepeu_ambient_vfx);
  const int prev_state =
      g_prev_tepeu_vfx_enabled.exchange(enabled ? 1 : 0, std::memory_order_relaxed);
  if (prev_state == 0 && enabled) {
    g_tepeu_vfx_reenable_until_ms.store(NowSteadyMs() + 250, std::memory_order_relaxed);
  }

  if (!enabled) {
    if (g_last_logged_suppressed_effect.exchange(effect_id, std::memory_order_relaxed) !=
        effect_id) {
      REXLOG_INFO("[Majin VFX] suppressed Tepeu ambient effect_id={} (majin_tepeu_ambient_vfx=false)",
                  effect_id);
    }
    if (REX_LOAD_U32(slot + 36) != 0u) {
      // Trigger native stop path (loc_8234B1F8) to cleanly stop active handles and clear slot+36.
      const uint32_t orig_trig = REX_LOAD_U32(slot + 20);
      const uint32_t orig_mode = REX_LOAD_U32(slot + 24);
      const uint32_t orig_time = REX_LOAD_U32(slot + 28);
      const uint32_t orig_inside = REX_LOAD_U32(task + 424);

      REX_STORE_U32(slot + 20, 1u);
      REX_STORE_U32(slot + 24, 2u);
      REX_STORE_U32(slot + 28, 2u);
      REX_STORE_U32(task + 424, 1u);

      __imp__sub_8234ACF0(ctx, base);

      REX_STORE_U32(slot + 20, orig_trig);
      REX_STORE_U32(slot + 24, orig_mode);
      REX_STORE_U32(slot + 28, orig_time);
      REX_STORE_U32(task + 424, orig_inside);
      REX_STORE_U32(slot + 36, 0u);
    }
    return;
  }

  const int64_t reenable_until = g_tepeu_vfx_reenable_until_ms.load(std::memory_order_relaxed);
  if (reenable_until != 0) {
    if (NowSteadyMs() <= reenable_until) {
      if (REX_LOAD_U32(slot + 20) == 0u && REX_LOAD_U32(slot + 24) == 1u &&
          REX_LOAD_U32(slot + 36) == 0u && REX_LOAD_U32(task + 424) != 0u &&
          REX_LOAD_U32(task + 428) == 0u) {
        REX_STORE_U32(task + 428, 1u);
        __imp__sub_8234ACF0(ctx, base);
        REX_STORE_U32(task + 428, 0u);
        return;
      }
    } else {
      g_tepeu_vfx_reenable_until_ms.store(0, std::memory_order_relaxed);
    }
  }

  __imp__sub_8234ACF0(ctx, base);
}
