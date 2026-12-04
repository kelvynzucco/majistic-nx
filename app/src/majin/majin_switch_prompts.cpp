// SPDX-License-Identifier: GPL-3.0-only
// majistic-nx: Kenney.nl Nintendo Switch controller button prompts (PAL 0.0.0.3).

#include "majin_switch_prompts.h"

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ui/image_decode.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstring>
#include <string>

REXCVAR_DEFINE_STRING(
    majin_button_prompts, "switch", "Majin",
    "Controller button prompt icons: switch (Kenney.nl Switch icons auto-synced with input_xbox_layout), "
    "switch_letters (Switch A/B/X/Y by letter), switch_position (Switch B/A/Y/X by physical position), "
    "or original (vanilla Xbox 360 icons). Live toggle.");

namespace majin {

namespace {

#include "majin_switch_prompts_data.inc"

enum class PromptMode : uint8_t {
  Original = 0,
  SwitchLetters = 1,
  SwitchPosition = 2,
};

std::atomic<uint8_t> g_active_mode{static_cast<uint8_t>(PromptMode::SwitchLetters)};
bool g_mode_initialized = false;
uint32_t g_replaced_count = 0;

std::string ToLowerAscii(std::string s) {
  for (char& ch : s) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return s;
}

PromptMode EvaluateModeFromCvars() {
  const std::string mode = ToLowerAscii(REXCVAR_GET(majin_button_prompts));
  if (mode == "original" || mode == "off" || mode == "xbox" || mode == "360" || mode == "false") {
    return PromptMode::Original;
  }
  if (mode == "switch_letters" || mode == "letters") {
    return PromptMode::SwitchLetters;
  }
  if (mode == "switch_position" || mode == "position") {
    return PromptMode::SwitchPosition;
  }
  // Default "switch" (Auto): mirror input_xbox_layout live so prompts always match physical presses.
  const std::string xbox_layout = rex::cvar::GetFlagByName("input_xbox_layout");
  return xbox_layout == "true" ? PromptMode::SwitchPosition : PromptMode::SwitchLetters;
}

const char* ModeName(PromptMode m) {
  switch (m) {
    case PromptMode::Original:
      return "original";
    case PromptMode::SwitchLetters:
      return "switch (letters)";
    case PromptMode::SwitchPosition:
      return "switch (position)";
  }
  return "unknown";
}

// Alpha-weighted 2x2 box filter for crisp RGBA8 mipmaps without dark transparency fringes.
void DownsampleAlphaWeighted(const uint8_t* src, uint32_t sw, uint32_t sh, uint8_t* dst, uint32_t dw, uint32_t dh) {
  for (uint32_t y = 0; y < dh; ++y) {
    const uint32_t sy0 = std::min(sh - 1u, y * 2u);
    const uint32_t sy1 = std::min(sh - 1u, y * 2u + 1u);
    for (uint32_t x = 0; x < dw; ++x) {
      const uint32_t sx0 = std::min(sw - 1u, x * 2u);
      const uint32_t sx1 = std::min(sw - 1u, x * 2u + 1u);
      const uint8_t* p00 = src + (sy0 * sw + sx0) * 4u;
      const uint8_t* p10 = src + (sy0 * sw + sx1) * 4u;
      const uint8_t* p01 = src + (sy1 * sw + sx0) * 4u;
      const uint8_t* p11 = src + (sy1 * sw + sx1) * 4u;

      const uint32_t a0 = p00[3], a1 = p10[3], a2 = p01[3], a3 = p11[3];
      const uint32_t sum_a = a0 + a1 + a2 + a3;
      uint8_t* out = dst + (y * dw + x) * 4u;
      out[3] = static_cast<uint8_t>((sum_a + 2u) / 4u);
      if (sum_a > 0u) {
        const uint32_t half = sum_a / 2u;
        out[0] = static_cast<uint8_t>((p00[0] * a0 + p10[0] * a1 + p01[0] * a2 + p11[0] * a3 + half) / sum_a);
        out[1] = static_cast<uint8_t>((p00[1] * a0 + p10[1] * a1 + p01[1] * a2 + p11[1] * a3 + half) / sum_a);
        out[2] = static_cast<uint8_t>((p00[2] * a0 + p10[2] * a1 + p01[2] * a2 + p11[2] * a3 + half) / sum_a);
      } else {
        out[0] = out[1] = out[2] = 0u;
      }
    }
  }
}

bool DecodeAndBuildMips(const PromptIconBlob& blob, PromptMipChain& out) {
  int w = 0, h = 0;
  std::vector<uint8_t> rgba = rex::ui::DecodeImageRGBA(blob.data, blob.size, w, h);
  if (rgba.empty() || w <= 0 || h <= 0 || w != 128 || h != 128) {
    REXLOG_WARN("[Majin Prompts] failed to decode embedded Switch prompt PNG ({} bytes, got {}x{})", blob.size, w, h);
    return false;
  }

  constexpr uint32_t kLevels = 8;  // 128, 64, 32, 16, 8, 4, 2, 1
  out.width = 128;
  out.height = 128;
  out.mip_levels = kLevels;

  uint32_t total_bytes = 0;
  for (uint32_t lvl = 0; lvl < kLevels; ++lvl) {
    out.level_offsets[lvl] = total_bytes;
    const uint32_t lw = std::max(1u, out.width >> lvl);
    const uint32_t lh = std::max(1u, out.height >> lvl);
    total_bytes += lw * lh * 4u;
  }

  out.data.resize(total_bytes);
  std::memcpy(out.data.data(), rgba.data(), size_t(out.width) * out.height * 4u);

  for (uint32_t lvl = 1; lvl < kLevels; ++lvl) {
    const uint32_t sw = std::max(1u, out.width >> (lvl - 1u));
    const uint32_t sh = std::max(1u, out.height >> (lvl - 1u));
    const uint32_t dw = std::max(1u, out.width >> lvl);
    const uint32_t dh = std::max(1u, out.height >> lvl);
    DownsampleAlphaWeighted(out.data.data() + out.level_offsets[lvl - 1u], sw, sh,
                            out.data.data() + out.level_offsets[lvl], dw, dh);
  }
  return true;
}

}  // namespace

bool UpdatePromptStatePerFrame() {
  const PromptMode next = EvaluateModeFromCvars();
  const uint8_t next_u8 = static_cast<uint8_t>(next);
  if (!g_mode_initialized) {
    g_mode_initialized = true;
    g_active_mode.store(next_u8, std::memory_order_relaxed);
    REXLOG_INFO("[Majin Prompts] initialized: mode={} (36 PAL 0.0.0.3 hashes, 34 Kenney.nl Switch PNGs)",
                ModeName(next));
    return false;
  }
  const uint8_t prev_u8 = g_active_mode.load(std::memory_order_relaxed);
  if (prev_u8 != next_u8) {
    g_active_mode.store(next_u8, std::memory_order_relaxed);
    g_replaced_count = 0;
    REXLOG_INFO("[Majin Prompts] live switch: {} -> {}", ModeName(static_cast<PromptMode>(prev_u8)), ModeName(next));
    return true;
  }
  return false;
}

uint64_t ComputePromptHash(uint32_t width, uint32_t height, const uint8_t* dxt5_level0, size_t bytes) {
  uint64_t h = 0xcbf29ce484222325ULL;
  auto mix = [&h](const uint8_t* p, size_t n) {
    for (size_t i = 0; i < n; ++i) {
      h ^= p[i];
      h *= 0x100000001b3ULL;
    }
  };
  const uint8_t wh[8] = {
      static_cast<uint8_t>(width & 0xFFu),
      static_cast<uint8_t>((width >> 8) & 0xFFu),
      static_cast<uint8_t>((width >> 16) & 0xFFu),
      static_cast<uint8_t>((width >> 24) & 0xFFu),
      static_cast<uint8_t>(height & 0xFFu),
      static_cast<uint8_t>((height >> 8) & 0xFFu),
      static_cast<uint8_t>((height >> 16) & 0xFFu),
      static_cast<uint8_t>((height >> 24) & 0xFFu),
  };
  mix(wh, sizeof(wh));
  mix(dxt5_level0, bytes);
  return h;
}

bool ResolvePromptTexture(uint64_t hash, uint32_t width, uint32_t height, PromptMipChain& out_mips,
                          bool& out_is_known) {
  out_is_known = false;
  constexpr size_t kCount = sizeof(kPromptHashes) / sizeof(kPromptHashes[0]);
  const PromptHashEntry* begin = kPromptHashes;
  const PromptHashEntry* end = kPromptHashes + kCount;
  const PromptHashEntry* it = std::lower_bound(
      begin, end, hash, [](const PromptHashEntry& e, uint64_t key) { return e.hash < key; });
  if (it == end || it->hash != hash || it->width != width || it->height != height) {
    return false;
  }

  out_is_known = true;
  if (!g_mode_initialized) {
    UpdatePromptStatePerFrame();
  }
  const PromptMode mode = static_cast<PromptMode>(g_active_mode.load(std::memory_order_relaxed));
  if (mode == PromptMode::Original) {
    return false;
  }

  const uint8_t icon_id = (mode == PromptMode::SwitchPosition) ? it->icon_position : it->icon_letters;
  constexpr size_t kIconCount = sizeof(kPromptIcons) / sizeof(kPromptIcons[0]);
  if (icon_id >= kIconCount) {
    return false;
  }
  if (!DecodeAndBuildMips(kPromptIcons[icon_id], out_mips)) {
    return false;
  }

  ++g_replaced_count;
  if (g_replaced_count == 1 || g_replaced_count == 16 || g_replaced_count == 36) {
    REXLOG_INFO("[Majin Prompts] replaced {} Switch prompt texture(s) (mode={})", g_replaced_count, ModeName(mode));
  }
  return true;
}

}  // namespace majin
