// SPDX-License-Identifier: GPL-3.0-only
// majistic-nx: Separate Text/UI and Audio/Voice Language Overrides (PAL 0.0.0.3).
// Adapted from majistic-recomp (language.cpp), probing assets via the mounted VFS.
//
// Hook points (PAL 0.0.0.3):
//   - sub_8216F170: Boot-time language initialization -> writes *(state + 0x15C48)
//   - sub_821AB0A0: Centralized voice/audio language updater (SoundManager*)

#include "../generated/renut_pch.h"

#include <rex/cvar.h>
#include <rex/filesystem/entry.h>
#include <rex/filesystem/vfs.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>

#include <array>
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>

REXCVAR_DEFINE_STRING(majin_text_language, "auto", "Majin",
                      "Text/UI language override (auto, en, po, sp, fr, ge, it, du, ru)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REXCVAR_DEFINE_STRING(majin_audio_language, "auto", "Majin",
                      "Audio/voice language override (auto, en, po, sp, fr, ge, it, du, ru)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace {

constexpr uint32_t kScenarioRootPtr = 0x82BA73D0u;
constexpr uint32_t kStatePtrOffset = 0x15128u;
constexpr uint32_t kLanguageIdOffset = 0x15C48u;
constexpr uint32_t kSoundForceEnOffset = 0x1722Cu;

struct LangEntry {
  uint32_t id;
  const char* code;
  const char* name;
  const char* pak_name;      // finalizedXBox360/KB/package/<pak_name>.pak
  const char* audio_suffix;  // finalizedXBox360/KB/sound/xbox360/rtd_<audio_suffix>
  bool supported_pal;
};

constexpr std::array<LangEntry, 10> kLanguages = {{
    {0, "jp", "Japanese",   "jp", "jp", false},
    {1, "en", "English",    "us", "en", true },
    {2, "du", "Dutch",      "du", "du", true },
    {3, "fr", "French",     "fr", "fr", true },
    {4, "it", "Italian",    "it", "it", true },
    {5, "ge", "German",     "ge", "ge", true },
    {6, "sp", "Spanish",    "sp", "sp", true },
    {7, "po", "Portuguese", "po", "po", true },
    {8, "ru", "Russian",    "ru", "ru", true },
    {9, "kr", "Korean",     "kr", nullptr, false},
}};

inline bool Span(uint32_t addr, uint32_t size) {
  return addr >= 0x10000u && addr <= UINT32_MAX - size;
}

std::string ToLowerTrimmed(std::string_view input) {
  size_t start = 0;
  while (start < input.size() && std::isspace(static_cast<unsigned char>(input[start]))) {
    ++start;
  }
  size_t end = input.size();
  while (end > start && std::isspace(static_cast<unsigned char>(input[end - 1]))) {
    --end;
  }
  std::string out;
  out.reserve(end - start);
  for (size_t i = start; i < end; ++i) {
    out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(input[i]))));
  }
  return out;
}

int32_t ParseLanguageId(std::string_view raw) {
  const std::string v = ToLowerTrimmed(raw);
  if (v.empty() || v == "auto" || v == "same" || v == "default") return -1;
  if (v == "jp" || v == "ja" || v == "japanese") return 0;
  if (v == "en" || v == "us" || v == "english") return 1;
  if (v == "du" || v == "nl" || v == "dutch") return 2;
  if (v == "fr" || v == "french") return 3;
  if (v == "it" || v == "italian") return 4;
  if (v == "ge" || v == "de" || v == "german") return 5;
  if (v == "sp" || v == "es" || v == "spanish") return 6;
  if (v == "po" || v == "pt" || v == "pt-br" || v == "pt-pt" || v == "portuguese") return 7;
  if (v == "ru" || v == "russian") return 8;
  if (v == "kr" || v == "ko" || v == "korean") return 9;
  return -2;
}

const LangEntry* FindLangEntry(uint32_t id) {
  return (id < kLanguages.size()) ? &kLanguages[id] : nullptr;
}

bool TextAssetsAvailable(const LangEntry& entry) {
  auto* ks = REX_KERNEL_STATE();
  auto* fs = ks ? ks->file_system() : nullptr;
  if (!fs) return true;
  const std::string path = std::string("game:\\finalizedXBox360\\KB\\package\\") + entry.pak_name + ".pak";
  auto* e = fs->ResolvePath(path);
  return e != nullptr && (e->attributes() & rex::filesystem::kFileAttributeDirectory) == 0;
}

bool AudioAssetsAvailable(const LangEntry& entry) {
  if (!entry.audio_suffix) return false;
  auto* ks = REX_KERNEL_STATE();
  auto* fs = ks ? ks->file_system() : nullptr;
  if (!fs) return true;
  const std::string path = std::string("game:\\finalizedXBox360\\KB\\sound\\xbox360\\rtd_") + entry.audio_suffix;
  auto* dir = fs->ResolvePath(path);
  return dir != nullptr && dir->child_count() > 0;
}

uint32_t ResolveStatePtr(uint8_t* base) {
  const uint32_t root = REX_LOAD_U32(kScenarioRootPtr);
  if (!Span(root, kStatePtrOffset + 4)) return 0;
  const uint32_t state = REX_LOAD_U32(root + kStatePtrOffset);
  if (!Span(state, kLanguageIdOffset + 4)) return 0;
  return state;
}

}  // namespace

// Boot-time language initialization (PAL 0.0.0.3: sub_8216F170)
REX_EXTERN(__imp__sub_8216F170);
REX_EXTERN(sub_8216F170) {
  __imp__sub_8216F170(ctx, base);

  const std::string raw = REXCVAR_GET(majin_text_language);
  const int32_t parsed = ParseLanguageId(raw);
  if (parsed == -1) {
    return;  // "auto" -> keep XGetLanguage / "language" cvar resolution
  }

  const uint32_t state = ResolveStatePtr(base);
  if (!state) return;

  uint32_t target_id = 1;  // English fallback
  if (parsed >= 0) {
    const LangEntry* entry = FindLangEntry(static_cast<uint32_t>(parsed));
    if (entry && entry->supported_pal && TextAssetsAvailable(*entry)) {
      target_id = entry->id;
    } else if (entry) {
      REXLOG_WARN("[Majin Language] Requested text language '{}' not available on PAL 0.0.0.3; falling back to English.",
                  entry->name);
    }
  } else {
    REXLOG_WARN("[Majin Language] Unknown text language '{}'; falling back to English.", raw);
  }

  REX_STORE_U32(state + kLanguageIdOffset, target_id);
  const LangEntry* applied = FindLangEntry(target_id);
  REXLOG_INFO("[Majin Language] Text/UI language set to {} (id={})",
              applied ? applied->name : "Unknown", target_id);
}

// Centralized audio/voice language updater (PAL 0.0.0.3: sub_821AB0A0)
REX_EXTERN(__imp__sub_821AB0A0);
REX_EXTERN(sub_821AB0A0) {
  const std::string raw = REXCVAR_GET(majin_audio_language);
  const int32_t parsed = ParseLanguageId(raw);
  if (parsed == -1) {
    __imp__sub_821AB0A0(ctx, base);
    return;
  }

  const uint32_t sound_mgr = ctx.r3.u32;
  const uint32_t state = ResolveStatePtr(base);
  if (!state || !Span(sound_mgr, kSoundForceEnOffset + 4)) {
    __imp__sub_821AB0A0(ctx, base);
    return;
  }

  uint32_t target_audio_id = 1;  // English fallback
  if (parsed >= 0) {
    const LangEntry* entry = FindLangEntry(static_cast<uint32_t>(parsed));
    if (entry && AudioAssetsAvailable(*entry)) {
      target_audio_id = entry->id;
    } else if (entry) {
      REXLOG_WARN("[Majin Language] Requested audio language '{}' has no voice assets; falling back to English.",
                  entry->name);
    }
  } else {
    REXLOG_WARN("[Majin Language] Unknown audio language '{}'; falling back to English.", raw);
  }

  const uint32_t orig_text_lang = REX_LOAD_U32(state + kLanguageIdOffset);
  const uint32_t orig_force_en = REX_LOAD_U32(sound_mgr + kSoundForceEnOffset);

  REX_STORE_U32(state + kLanguageIdOffset, target_audio_id);
  REX_STORE_U32(sound_mgr + kSoundForceEnOffset, 0u);

  __imp__sub_821AB0A0(ctx, base);

  REX_STORE_U32(state + kLanguageIdOffset, orig_text_lang);
  REX_STORE_U32(sound_mgr + kSoundForceEnOffset, orig_force_en);

  static uint32_t s_last_logged_audio = 0xFFFFFFFFu;
  if (s_last_logged_audio != target_audio_id) {
    const LangEntry* applied = FindLangEntry(target_audio_id);
    const LangEntry* text_entry = FindLangEntry(orig_text_lang);
    REXLOG_INFO("[Majin Language] Voice language set to {} (id={}) while Text/UI remains {} (id={})",
                applied ? applied->name : "Unknown", target_audio_id,
                text_entry ? text_entry->name : "Unknown", orig_text_lang);
    s_last_logged_audio = target_audio_id;
  }
}
