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
#include <rex/ppc/context.h>

REXCVAR_DEFINE_BOOL(majin_dof, true, "Majin",
                    "Depth of Field post-processing pass (disabled by default on Switch for GPU relief)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(majin_bloom, true, "Majin",
                    "Glare and specular bloom post-processing pass (disabled by default on Switch for GPU relief)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(majin_tyndall, true, "Majin",
                    "Full-screen volumetric sun god-rays filter (filterTyndall360)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_BOOL(majin_pause_distortion, true, "Majin",
                    "Screen wave distortion effect behind pause and map menus")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

void Majin_DofEnabled(PPCRegister& r11) {
  if (!REXCVAR_GET(majin_dof)) {
    r11.u64 = 0;
  }
}

void Majin_BloomEnabled(PPCRegister& r11) {
  if (!REXCVAR_GET(majin_bloom)) {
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

REX_EXTERN(__imp__sub_821A2C10);
REX_EXTERN(sub_821A2C10) {
  if (!REXCVAR_GET(majin_bloom)) {
    return;
  }
  __imp__sub_821A2C10(ctx, base);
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
