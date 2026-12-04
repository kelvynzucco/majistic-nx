// SPDX-License-Identifier: GPL-3.0-only
// majistic-nx: Camera field-of-view multiplier with synced frustum and shadow-cascade culling (PAL 0.0.0.3).
// Adapted from Majin Recomp (camera_fov.cpp, Issue #25); capped at 1.00x (original) for Switch handheld framing
// and GPU/draw-call relief (0.80x narrows frustum solid angle by ~36% and tightens PSSM shadow cascades).

#include "../title_midasm_hooks.h"

#include <rex/cvar.h>
#include <rex/ppc/context.h>

#include <algorithm>
#include <cmath>

REXCVAR_DEFINE_DOUBLE(
    majin_fov_scale, 1.0, "Majin",
    "Camera field of view and frustum culling multiplier (0.80 = Switch handheld default, 1.00 = original)")
    .range(0.5, 1.0)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace {

constexpr double kDegToRad = 3.14159265358979323846 / 180.0;

inline double GetClampedFovScale() {
  const double scale = REXCVAR_GET(majin_fov_scale);
  if (!std::isfinite(scale)) return 1.0;
  return std::clamp(scale, 0.5, 1.0);
}

inline void ScaleDegrees(PPCRegister& f) {
  const double scale = GetClampedFovScale();
  if (scale != 1.0 && std::isfinite(f.f64)) {
    f.f64 = double(float(std::clamp(f.f64 * scale, 10.0, 150.0)));
  }
}

inline void ScaleRadians(PPCRegister& f) {
  const double scale = GetClampedFovScale();
  if (scale != 1.0 && std::isfinite(f.f64)) {
    constexpr double kMinFovRad = 10.0 * kDegToRad;
    constexpr double kMaxFovRad = 150.0 * kDegToRad;
    f.f64 = double(float(std::clamp(f.f64 * scale, kMinFovRad, kMaxFovRad)));
  }
}

}  // namespace

void Majin_FovFrustumA(PPCRegister& f) { ScaleDegrees(f); }
void Majin_FovFrustumB(PPCRegister& f) { ScaleDegrees(f); }
void Majin_FovFrustumRad(PPCRegister& f) { ScaleRadians(f); }
void Majin_FovProjection(PPCRegister& f) { ScaleDegrees(f); }

void Majin_ClampTanHalfHfov(PPCRegister& f) {
  if (!std::isfinite(f.f64)) {
    f.f64 = 1.0;
  } else {
    f.f64 = double(float(std::clamp(f.f64, -10.0, 10.0)));
  }
}

void Majin_ActorConeCullThreshold(PPCRegister& f0) {
  // Keep vanilla actor/gimmick wake cone (cos(45 deg) = ~0.7071) when narrowing FOV (<= 1.0x)
  // so nearby off-screen enemies and gimmicks never sleep prematurely during combat.
  (void)f0;
}
