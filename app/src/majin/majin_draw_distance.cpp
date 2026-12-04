// SPDX-License-Identifier: GPL-3.0-only
// majistic-nx: Lean Draw Distance Multiplier for Nintendo Switch (PAL 0.0.0.3).
// Adapted from majistic-recomp (draw_distance.cpp), stripped of >1.0x open-world
// neighbor-slot RAM promotion to keep Switch memory usage strictly bounded.

#include "../generated/renut_pch.h"
#include "../title_midasm_hooks.h"

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

REXCVAR_DEFINE_DOUBLE(
    majin_draw_distance_scale, 1.0, "Majin",
    "Draw distance multiplier (0.50 = aggressive relief, 0.70 = Switch handheld default, 1.0 = original)")
    .range(0.5, 1.5)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_DOUBLE(
    majin_foliage_density, 1.0, "Majin",
    "Instanced ground vegetation density multiplier (0.0 = Off, 0.25 = 25%, 0.5 = 50%, 1.0 = Full; preserves tree canopies and architecture)")
    .range(0.0, 1.0)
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

// --- Instanced Ground Vegetation Density (Phase 3, PAL 0.0.0.3) ---
// Hooks:
//   - sub_8236CE40 (MapInstanceBatch::Create): inspects exact ASCII "insNNN" asset name at r31+48.
//     If allowlisted as ground grass/plants/ferns/scrub/undergrowth bushes, deterministically
//     Fisher-Yates shuffles the private 64-byte Matrix4x4[N] array at r31+36 once at load time
//     so any prefix [0..K) is a natural, spatially uniform sample (25% subset of 50% subset of 100%),
//     and registers the newly constructed CInstancedModel* (r31+44).
//   - sub_8236CA60 (MapInstanceBatch::Destroy): unregisters CInstancedModel* (r31+44) on unload so
//     recycled heap addresses are never misclassified.
//   - sub_8233DE98 (CModel::Draw): fast-path bypass for non-instanced models (model+644 == 0) and
//     non-tagged batches (trees, canopies, trunks, pillars, arches, walls, rocks, ice). For tagged
//     ground foliage batches:
//       * Off (0.0) or effective_count == 0: early-culls (model+624 = 1) skipping CPU, Pre-Z,
//         shadow map, and main passes completely.
//       * 25% / 50%: temporarily writes effective_count to model+844 for __imp__sub_8233DE98 and
//         restores orig_count immediately after, keeping shadows, Pre-Z, and AABB 100% in sync.
namespace {

struct TrackedFoliageBatch {
  uint32_t orig_count = 0;
  uint32_t asset_id = 0;
  double batch_phase = 0.5;
};

constexpr size_t kFoliageBloomWords = 16;  // 1024-bit L1-resident bloom filter for fast negative checks
std::mutex g_foliage_mutex;
std::unordered_map<uint32_t, TrackedFoliageBatch> g_foliage_batches;
std::array<std::atomic<uint64_t>, kFoliageBloomWords> g_foliage_bloom{};
std::atomic<uint32_t> g_foliage_tracked_count{0};

inline uint32_t SplitMix32(uint32_t x) {
  x += 0x9E3779B9u;
  x = (x ^ (x >> 16)) * 0x85EBCA6Bu;
  x = (x ^ (x >> 13)) * 0xC2B2AE35u;
  return x ^ (x >> 16);
}

inline uint32_t BloomHash(uint32_t model_ptr) {
  return SplitMix32(model_ptr >> 4) & 1023u;
}

inline void BloomSet(uint32_t model_ptr) {
  const uint32_t bit = BloomHash(model_ptr);
  g_foliage_bloom[bit >> 6].fetch_or(1ull << (bit & 63u), std::memory_order_relaxed);
}

inline bool BloomMayContain(uint32_t model_ptr) {
  const uint32_t bit = BloomHash(model_ptr);
  return (g_foliage_bloom[bit >> 6].load(std::memory_order_relaxed) & (1ull << (bit & 63u))) != 0;
}

void RebuildBloomLocked() {
  std::array<uint64_t, kFoliageBloomWords> bits{};
  for (const auto& [ptr, _] : g_foliage_batches) {
    const uint32_t b = BloomHash(ptr);
    bits[b >> 6] |= (1ull << (b & 63u));
  }
  for (size_t i = 0; i < kFoliageBloomWords; ++i) {
    g_foliage_bloom[i].store(bits[i], std::memory_order_relaxed);
  }
  g_foliage_tracked_count.store(static_cast<uint32_t>(g_foliage_batches.size()),
                                std::memory_order_relaxed);
}

// Audited allowlist of instanced ground vegetation ("insNNN") across all 5 areas.
// Strictly EXCLUDES all tree canopies (ins122, 206, 215, 221, 222, 225, 235, 302, 303, 317, 318),
// tree trunks/bark/branches/roots (ins104, 121, 201, 205, 209-211, 220, 226, 234, 242, 246, 250,
// 252, 253, 301, 400, 407, 410), tall wall ivy (ins106), architectural props/walls/arches/pillars/
// crystals/ice/rocks, and all gameplay gimmicks (gim*.pak).
bool ParseGroundFoliageAssetId(const char* name, uint32_t& out_id) {
  if (!name || name[0] != 'i' || name[1] != 'n' || name[2] != 's') {
    return false;
  }
  uint32_t id = 0;
  int digits = 0;
  for (const char* p = name + 3; *p != '\0'; ++p) {
    if (*p < '0' || *p > '9' || digits >= 4) {
      return false;
    }
    id = id * 10u + static_cast<uint32_t>(*p - '0');
    ++digits;
  }
  if (digits < 3) {
    return false;
  }

  switch (id) {
    // Area 1: syokubutu, map103plant, fd_plants (excludes ins104 branch, ins106 10m wall ivy,
    // ins112-113 walls, ins121 tree trunk, ins122 tree canopy)
    case 101: case 102: case 103: case 105:
    case 107: case 108: case 109: case 110: case 111:
    case 114: case 115: case 116: case 117: case 118: case 119: case 120:
    case 123: case 124: case 125: case 126:
    // Area 2: plant001, flower (223), shida fern (224), map209kusaA (227-232, 236, 244, 247, 248),
    // map202p (237-239), yf_reaf01 low ground clumps (240-241), ct_kusa (249, 251)
    case 202: case 203: case 204:
    case 223: case 224:
    case 227: case 228: case 229: case 230: case 231: case 232:
    case 236: case 237: case 238: case 239: case 240: case 241:
    case 244: case 247: case 248: case 249: case 251:
    // Area 3: wt_kbGrass02 (304-307, 324-325), map305syokubutu (326-328)
    // (excludes ins302/303/317/318 tree canopies, ins314 crystal-cave moss/spores)
    case 304: case 305: case 306: case 307:
    case 324: case 325: case 326: case 327: case 328:
    // Area 4: sd_plat_A/B desert scrub/plants
    case 402: case 403: case 404: case 408:
    // Area 5 (and Area 3): map502sigemi001 undergrowth bushes (excludes arches/pillars/walls)
    case 511: case 512: case 513: case 514: case 515: case 516:
      out_id = id;
      return true;
    default:
      return false;
  }
}

double GetClampedFoliageDensity() {
  const double d = REXCVAR_GET(majin_foliage_density);
  if (!std::isfinite(d)) return 1.0;
  return std::clamp(d, 0.0, 1.0);
}

void ShuffleInstanceMatricesInPlace(uint8_t* mem_base,
                                    uint32_t matrices_ptr,
                                    uint32_t count,
                                    uint32_t seed) {
  if (count <= 2u || !ValidGuestPtr(matrices_ptr)) {
    return;
  }
  uint8_t* arr = mem_base + matrices_ptr;
  uint8_t tmp[64];
  uint32_t state = seed;
  for (uint32_t i = count - 1u; i > 0u; --i) {
    state = SplitMix32(state);
    const uint32_t j = state % (i + 1u);
    if (i != j) {
      std::memcpy(tmp, arr + static_cast<size_t>(i) * 64u, 64u);
      std::memcpy(arr + static_cast<size_t>(i) * 64u, arr + static_cast<size_t>(j) * 64u, 64u);
      std::memcpy(arr + static_cast<size_t>(j) * 64u, tmp, 64u);
    }
  }
}

uint32_t ComputeEffectiveInstanceCount(const TrackedFoliageBatch& batch, double density) {
  if (density <= 0.001) {
    return 0u;
  }
  if (density >= 0.999) {
    return batch.orig_count;
  }
  const double exact = static_cast<double>(batch.orig_count) * density;
  const uint32_t k = static_cast<uint32_t>(std::floor(exact + batch.batch_phase));
  return std::min(k, batch.orig_count);
}

}  // namespace

// MapInstanceBatch::Destroy (sub_8236CA60, PAL 0.0.0.3): unregister destroyed CInstancedModel*.
REX_EXTERN(__imp__sub_8236CA60);
REX_EXTERN(sub_8236CA60) {
  const uint32_t batch_obj = ctx.r3.u32;
  if (ValidGuestPtr(batch_obj)) {
    const uint32_t model_ptr = REX_LOAD_U32(batch_obj + 44);
    if (ValidGuestPtr(model_ptr) &&
        g_foliage_tracked_count.load(std::memory_order_relaxed) != 0u &&
        BloomMayContain(model_ptr)) {
      std::lock_guard<std::mutex> lock(g_foliage_mutex);
      if (g_foliage_batches.erase(model_ptr) != 0u) {
        RebuildBloomLocked();
      }
    }
  }
  __imp__sub_8236CA60(ctx, base);
}

// MapInstanceBatch::Create (sub_8236CE40, PAL 0.0.0.3): tag allowlisted ground-vegetation batches
// and deterministically permute their Matrix4x4[N] arrays in-place for uniform density thinning.
REX_EXTERN(__imp__sub_8236CE40);
REX_EXTERN(sub_8236CE40) {
  const uint32_t batch_obj = ctx.r3.u32;
  bool is_ground_foliage = false;
  uint32_t asset_id = 0;
  uint32_t orig_count = 0;
  double batch_phase = 0.5;

  if (ValidGuestPtr(batch_obj)) {
    char name_buf[32]{};
    std::memcpy(name_buf, base + batch_obj + 48u, sizeof(name_buf) - 1u);
    name_buf[sizeof(name_buf) - 1u] = '\0';

    const uint32_t matrices_ptr = REX_LOAD_U32(batch_obj + 36);
    orig_count = REX_LOAD_U32(batch_obj + 40);

    if (ParseGroundFoliageAssetId(name_buf, asset_id) && ValidGuestPtr(matrices_ptr) &&
        orig_count > 0u && orig_count <= 65536u) {
      // Derive a stable spatial seed from instance 0 translation (offsets +48/+52/+56 in Matrix4x4).
      const uint32_t tx_bits = REX_LOAD_U32(matrices_ptr + 48);
      const uint32_t ty_bits = REX_LOAD_U32(matrices_ptr + 52);
      const uint32_t tz_bits = REX_LOAD_U32(matrices_ptr + 56);
      const uint32_t seed =
          SplitMix32(asset_id * 2654435761u ^ orig_count ^ tx_bits ^ (ty_bits * 31u) ^ tz_bits);
      batch_phase = static_cast<double>(seed & 0xFFFFu) / 65536.0;
      ShuffleInstanceMatricesInPlace(base, matrices_ptr, orig_count, seed);
      is_ground_foliage = true;
    } else if (name_buf[0] != '\0') {
      static std::atomic<uint32_t> logged_preserved{0};
      if (logged_preserved.fetch_add(1, std::memory_order_relaxed) < 8u) {
        REXLOG_INFO("[Majin Foliage] preserved non-ground batch '{}' (instances={})",
                    name_buf, orig_count);
      }
    }
  }

  __imp__sub_8236CE40(ctx, base);

  if (is_ground_foliage && ValidGuestPtr(batch_obj)) {
    const uint32_t model_ptr = REX_LOAD_U32(batch_obj + 44);
    if (ValidGuestPtr(model_ptr)) {
      static std::atomic<uint32_t> logged_batches{0};
      const uint32_t n_logged = logged_batches.fetch_add(1, std::memory_order_relaxed);
      if (n_logged < 8u) {
        REXLOG_INFO("[Majin Foliage] tagged ground batch ins{} (model=0x{:08X}, instances={})",
                    asset_id, model_ptr, orig_count);
      }
      std::lock_guard<std::mutex> lock(g_foliage_mutex);
      g_foliage_batches[model_ptr] = TrackedFoliageBatch{orig_count, asset_id, batch_phase};
      BloomSet(model_ptr);
      g_foliage_tracked_count.store(static_cast<uint32_t>(g_foliage_batches.size()),
                                    std::memory_order_relaxed);
    }
  }
}

// CModel::Draw (sub_8233DE98, PAL 0.0.0.3): applies majin_foliage_density to tagged ground-foliage
// instanced batches across main, Pre-Z, and shadow passes identically (zero ghost shadows).
REX_EXTERN(__imp__sub_8233DE98);
REX_EXTERN(sub_8233DE98) {
  const double density = GetClampedFoliageDensity();
  if (density >= 0.999 || g_foliage_tracked_count.load(std::memory_order_relaxed) == 0u) {
    __imp__sub_8233DE98(ctx, base);
    return;
  }

  const uint32_t model_ptr = ctx.r3.u32;
  if (!ValidGuestPtr(model_ptr) || REX_LOAD_U32(model_ptr + 644) == 0u ||
      !BloomMayContain(model_ptr)) {
    __imp__sub_8233DE98(ctx, base);
    return;
  }

  TrackedFoliageBatch batch{};
  bool found = false;
  {
    std::lock_guard<std::mutex> lock(g_foliage_mutex);
    const auto it = g_foliage_batches.find(model_ptr);
    if (it != g_foliage_batches.end()) {
      batch = it->second;
      found = true;
    }
  }

  if (!found) {
    __imp__sub_8233DE98(ctx, base);
    return;
  }

  const uint32_t effective_count = ComputeEffectiveInstanceCount(batch, density);
  if (effective_count == 0u) {
    // Match native early-cull exit (loc_8233E114): mark model culled (model+624 = 1) and skip all work.
    REX_STORE_U32(model_ptr + 624, 1u);
    return;
  }

  if (effective_count < batch.orig_count) {
    const uint32_t prev_count = REX_LOAD_U32(model_ptr + 844);
    REX_STORE_U32(model_ptr + 844, effective_count);
    __imp__sub_8233DE98(ctx, base);
    REX_STORE_U32(model_ptr + 844, prev_count);
    return;
  }

  __imp__sub_8233DE98(ctx, base);
}
