// SPDX-License-Identifier: GPL-3.0-only
// majistic-nx: Lean Draw Distance Multiplier for Nintendo Switch (PAL 0.0.0.3).
// Adapted from majistic-recomp (draw_distance.cpp), stripped of >1.0x open-world
// neighbor-slot RAM promotion to keep Switch memory usage strictly bounded.

#include "../generated/renut_pch.h"
#include "../title_midasm_hooks.h"

#include <rex/cvar.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>

REXCVAR_DEFINE_DOUBLE(
    majin_draw_distance_scale, 1.0, "Majin",
    "Draw distance multiplier (0.50 = aggressive relief, 0.70 = Switch handheld default, 1.0 = original)")
    .range(0.5, 1.5)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace {

inline bool ValidGuestPtr(uint32_t addr) {
  return addr >= 0x10000u && addr < 0xF0000000u;
}

inline double GetClampedDrawDistanceScale() {
  const double scale = REXCVAR_GET(majin_draw_distance_scale);
  if (!std::isfinite(scale)) return 1.0;
  return std::clamp(scale, 0.5, 1.5);
}

// Quadratic curve for instanced vegetation (mapXXX_ins):
//   0.50x -> 0.25x (trims near/mid foliage aggressively)
//   0.70x -> 0.49x (balanced Switch handheld relief)
//   1.00x -> 1.00x (exact vanilla)
inline double GetFoliageDrawDistanceScale() {
  const double scale = GetClampedDrawDistanceScale();
  return scale * scale;
}

inline uint32_t LoadU32(uint32_t address) {
  if (!ValidGuestPtr(address)) return 0;
  uint32_t v = 0;
  std::memcpy(&v, REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(address), 4);
  return std::byteswap(v);
}

inline float LoadF32(uint32_t address) {
  return std::bit_cast<float>(LoadU32(address));
}

inline void StoreF32(uint32_t address, float value) {
  if (!ValidGuestPtr(address)) return;
  const uint32_t be = std::byteswap(std::bit_cast<uint32_t>(value));
  std::memcpy(REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(address), &be, 4);
}

// Inspects a 608-byte CMaterial descriptor (+296 uint32_t Big-Endian blend_mode):
//   0 = Opaque, 1 = Alpha-Test Cutout, 2 = Translucent Alpha-Blend,
//   3 = Alpha-Test Dither / Foliage Fade, 4 = Additive Blend, 5 = Reverse-Subtract Blend.
// Keep modes 2, 4, 5 protected so magic barriers and auras are never clipped.
bool IsTranslucentOrEffectMaterial(uint32_t mat_addr) {
  if (!ValidGuestPtr(mat_addr)) return false;
  const uint32_t blend_mode = LoadU32(mat_addr + 296);
  return blend_mode == 2 || blend_mode == 4 || blend_mode == 5;
}

}  // namespace

// Character & Gimmick CPU distance culling thresholds in sub_8233DE98 (PAL 0.0.0.3)
void Majin_DrawDistanceScale(PPCRegister& f) {
  const double scale = GetClampedDrawDistanceScale();
  if (scale != 1.0 && std::isfinite(f.f64) && f.f64 > 0.0) {
    f.f64 = double(float(f.f64 * scale));
  }
}

// Instanced vegetation (mapXXX_ins, model+644 != 0) CPU distance culling in sub_8233DE98
void Majin_InstanceDrawDistanceScale(PPCRegister& f) {
  const double scale = GetFoliageDrawDistanceScale();
  if (scale != 1.0 && std::isfinite(f.f64) && f.f64 > 0.0) {
    f.f64 = double(float(f.f64 * scale));
  }
}

// Foliage / Bush / Grass GPU shader fade-out threshold (636(r28) -> constant 3164(r25)) in sub_8218B600
void Majin_FoliageFadeScale(PPCRegister& f, PPCRegister& mat, PPCRegister& model) {
  const double scale = GetFoliageDrawDistanceScale();
  if (scale != 1.0 && std::isfinite(f.f64) && f.f64 > 0.0) {
    if (IsTranslucentOrEffectMaterial(mat.u32) ||
        (ValidGuestPtr(model.u32) && LoadU32(model.u32 + 544) != 0)) {
      return;
    }
    f.f64 = double(float(f.f64 * scale));
  }
}

// Instanced vegetation with isCullByDistance == 0 (loc_8218B910 in sub_8218B600):
// When scale < 1.0x, apply a smooth GPU shader fade using a 70m virtual base distance.
void Majin_FoliageCullOffFade(PPCRegister& ins_clip_vec,
                              PPCRegister& mat,
                              PPCRegister& model,
                              PPCRegister& render_cfg) {
  const double raw_scale = GetClampedDrawDistanceScale();
  if (raw_scale >= 1.0) return;
  if (!ValidGuestPtr(ins_clip_vec.u32) || !ValidGuestPtr(render_cfg.u32)) return;
  if (IsTranslucentOrEffectMaterial(mat.u32) ||
      (ValidGuestPtr(model.u32) && LoadU32(model.u32 + 544) != 0)) {
    return;
  }

  const float fade_start_mul = LoadF32(render_cfg.u32 + 492);
  const float fade_end_mul = LoadF32(render_cfg.u32 + 1252);
  if (!std::isfinite(fade_start_mul) || !std::isfinite(fade_end_mul) ||
      fade_start_mul <= 0.0f || fade_end_mul <= 0.0f) {
    return;
  }

  constexpr double kVirtualCullOffBaseDist = 7000.0;
  const double dist = kVirtualCullOffBaseDist * (raw_scale * raw_scale);
  StoreF32(ins_clip_vec.u32 + 0, static_cast<float>(dist * fade_start_mul));
  StoreF32(ins_clip_vec.u32 + 4, static_cast<float>(dist * fade_end_mul));
}

// Shadow cascade split update: sub_8218DD60 (PAL 0.0.0.3)
// Scales gameplay shadow far (env+3484, default 4000.0 = 40m) smoothly with draw distance,
// leaving cutscene demoShadowFar (env+3476, 15m) untouched.
REX_EXTERN(__imp__sub_8218DD60);
REX_EXTERN(sub_8218DD60) {
  const double scale = GetClampedDrawDistanceScale();
  const uint32_t env = ctx.r3.u32;
  if (scale != 1.0 && ValidGuestPtr(env)) {
    const uint32_t orig_far_bits = REX_LOAD_U32(env + 3484);
    const float orig_far = std::bit_cast<float>(orig_far_bits);
    if (std::isfinite(orig_far) && orig_far > 0.0f) {
      const double shadow_scale = (scale < 1.0) ? scale : (1.0 + (scale - 1.0) * 0.5);
      const float scaled_far = static_cast<float>(static_cast<double>(orig_far) * shadow_scale);
      REX_STORE_U32(env + 3484, std::bit_cast<uint32_t>(scaled_far));

      __imp__sub_8218DD60(ctx, base);

      REX_STORE_U32(env + 3484, orig_far_bits);
      return;
    }
  }
  __imp__sub_8218DD60(ctx, base);
}
