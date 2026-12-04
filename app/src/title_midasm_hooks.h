// SPDX-License-Identifier: GPL-3.0-only
// majistic-nx: Declarations for title-specific mid-asm hook callbacks (app/config/renut_hooks.toml).
// Included automatically by app/generated/renut_pch.h via __has_include("title_midasm_hooks.h").
#pragma once

#include <rex/ppc/context.h>

// Draw distance scaling (app/src/majin/majin_draw_distance.cpp)
void Majin_DrawDistanceScale(PPCRegister& f);
void Majin_InstanceDrawDistanceScale(PPCRegister& f);
void Majin_FoliageFadeScale(PPCRegister& f, PPCRegister& mat, PPCRegister& model);
void Majin_FoliageCullOffFade(PPCRegister& ins_clip_vec,
                              PPCRegister& mat,
                              PPCRegister& model,
                              PPCRegister& render_cfg);

// Camera FOV & frustum/shadow-cascade culling sync (app/src/majin/majin_camera_fov.cpp)
void Majin_FovFrustumA(PPCRegister& f);
void Majin_FovFrustumB(PPCRegister& f);
void Majin_FovFrustumRad(PPCRegister& f);
void Majin_FovProjection(PPCRegister& f);
void Majin_ClampTanHalfHfov(PPCRegister& f);
void Majin_ActorConeCullThreshold(PPCRegister& f0);

// SysKemumaki post-effect gates (app/src/majin/majin_post_effects.cpp)
void Majin_DofEnabled(PPCRegister& r11);
void Majin_BloomEnabled(PPCRegister& r11);
void Majin_TyndallEnabled(PPCRegister& r11);
void Majin_PauseDistortionEnabled(PPCRegister& f0);
