// SPDX-License-Identifier: GPL-3.0-only
// majistic-nx: Kenney.nl Nintendo Switch controller button prompts (PAL 0.0.0.3).
// Replaces Majin's 36 Xbox 360 Scaleform DXT5 button prompt textures with crisp
// 128x128 RGBA8 Switch icons (CC0 1.0 Universal), auto-synced live with input_xbox_layout.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace majin {

struct PromptMipChain {
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t mip_levels = 0;
  std::vector<uint8_t> data;
  uint32_t level_offsets[8] = {};

  const uint8_t* LevelData(uint32_t level) const {
    return data.data() + level_offsets[level];
  }
};

// Called once per render frame from textures.cpp AdvanceTextureFrameLocked().
// Refreshes the active mode from majin_button_prompts and input_xbox_layout.
// Returns true if the active prompt mode changed since the previous frame
// (signaling textures.cpp to retire cached prompt textures for instant live swap).
bool UpdatePromptStatePerFrame();

// FNV-1a 64-bit hash over little-endian (width, height) + untiled host-endian DXT5 level 0 bytes.
uint64_t ComputePromptHash(uint32_t width, uint32_t height, const uint8_t* dxt5_level0, size_t bytes);

// Checks whether (hash, width, height) matches one of Majin's 36 PAL 0.0.0.3 prompt textures.
// Sets out_is_known = true whenever the hash is a known prompt (even if mode == "original",
// so live toggling Original -> Switch can retire and rebuild it immediately).
// Returns true and populates out_mips (128x128 RGBA8, 8 alpha-weighted mip levels) when
// replacement is active.
bool ResolvePromptTexture(uint64_t hash, uint32_t width, uint32_t height, PromptMipChain& out_mips,
                          bool& out_is_known);

}  // namespace majin
