// SPDX-License-Identifier: GPL-3.0-only
// majistic-nx: Intro Logo Skip Hook (PAL 0.0.0.3 ONLY; locked 30 FPS — no 60 FPS code).
// Adapted from majistic-recomp (timing.cpp).

#include "../generated/renut_pch.h"

#include <rex/cvar.h>
#include <rex/logging.h>

#include <cstdint>

REXCVAR_DEFINE_BOOL(majin_skip_intro_logos, false, "Majin",
                    "Skip startup publisher and developer logos and jump directly to the title screen")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace {

constexpr uint32_t kScenarioRootPtr = 0x82BA73D0u;
constexpr uint32_t kTitleLogoVtable = 0x820EC274u;
constexpr uint32_t kLogoEndFlagCallLR = 0x821CECE0u;  // PAL 0.0.0.3
constexpr uint32_t kGuestTrueString = 0x820EB20Cu;

inline bool Span(uint32_t object, uint32_t size) {
  return object >= 0x10000u && object <= UINT32_MAX - size;
}

}  // namespace

// SceneTitleLogo::Update (PAL 0.0.0.3: sub_821CEB68)
REX_EXTERN(__imp__sub_821CEB68);
REX_EXTERN(sub_821CEB68) {
  const uint32_t object = ctx.r3.u32;
  const bool valid_logo = Span(object, 68) && REX_LOAD_U32(object) == kTitleLogoVtable;
  const uint32_t state_before = valid_logo ? REX_LOAD_U32(object + 48) : 0;
  if (valid_logo && state_before == 0 && REXCVAR_GET(majin_skip_intro_logos)) {
    // Bypass logo movie creation (state 0), fade-in (1), playback (2), and fade-out (3),
    // jumping directly to state 4 (essential package wait + init) and state 5 (transition).
    constexpr uint32_t kFadeManagerOffset = 0x15114u;
    const uint32_t scenario = REX_LOAD_U32(kScenarioRootPtr);
    if (Span(scenario, kFadeManagerOffset + 4)) {
      const uint32_t fade_mgr = REX_LOAD_U32(scenario + kFadeManagerOffset);
      if (Span(fade_mgr, 7284)) {
        REX_STORE_U32(fade_mgr + 20, 0u);
        REX_STORE_U32(fade_mgr + 24, 0u);
        REX_STORE_U32(fade_mgr + 28, 0u);  // fade-in inactive
        REX_STORE_U32(fade_mgr + 32, 0u);  // fade-out inactive
        REX_STORE_U32(fade_mgr + 36, 1u);  // fade-out completed (solid black)
        REX_STORE_U32(fade_mgr + 40, 0u);
        REX_STORE_U32(fade_mgr + 52, 0u);
        REX_STORE_U32(fade_mgr + 60, 0u);
        REX_STORE_U32(fade_mgr + 7272, 0u);
      }
    }
    REX_STORE_U32(object + 48, 4u);
    static bool announced = false;
    if (!announced) {
      REXLOG_INFO("[Majin Skip Logos] bypassed startup logo movie and fades (state 0 -> 4)");
      announced = true;
    }
  }
  __imp__sub_821CEB68(ctx, base);
}

// Scaleform GFx Invoke (PAL 0.0.0.3: sub_823D4B80) — fallback completion if logo SWF runs.
REX_EXTERN(__imp__sub_823D4B80);
REX_EXTERN(sub_823D4B80) {
  if (uint32_t(ctx.lr) == kLogoEndFlagCallLR && REXCVAR_GET(majin_skip_intro_logos)) {
    static bool announced = false;
    if (!announced) {
      REXLOG_INFO("[Majin Skip Logos] fallback logo movie completion on tick 1");
      announced = true;
    }
    ctx.r3.u64 = kGuestTrueString;
    return;
  }
  __imp__sub_823D4B80(ctx, base);
}
