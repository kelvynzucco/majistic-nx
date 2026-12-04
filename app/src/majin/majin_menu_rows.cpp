// SPDX-License-Identifier: GPL-3.0-only
// majistic-nx: Majin-specific rows appended to the in-game Settings menu (game_menu.h).

#include "majin_menu_rows.h"
#include "../game_menu.h"

#include <rex/cvar.h>

#include <algorithm>
#include <string>
#include <vector>

namespace majin {

namespace {

using Setting = blur::GameMenuDialog::Setting;
using Choice = blur::GameMenuDialog::Choice;

Choice C(std::string label, std::string raw, std::string toml) {
  return {std::move(label), std::move(raw), std::move(toml)};
}

Choice Q(std::string label, std::string raw) {
  std::string toml = "\"" + raw + "\"";
  return {std::move(label), std::move(raw), std::move(toml)};
}

std::vector<Choice> MakeLanguageChoices() {
  return {
      Q("Auto", "auto"),
      Q("English", "en"),
      Q("Portugues", "po"),
      Q("Espanol", "sp"),
      Q("Francais", "fr"),
      Q("Deutsch", "ge"),
      Q("Italiano", "it"),
      Q("Nederlands", "du"),
      Q("Russkiy", "ru"),
  };
}

void AppendMajinRows(std::vector<Setting>& settings, int /*language_row*/, const std::string& /*file*/) {
  auto add = [&](std::string label, std::string key, bool restart, std::vector<Choice> choices, int def,
                 std::string help, bool always_in_file = true) {
    if (!rex::cvar::GetFlagInfo(key)) return;
    Setting x;
    x.label = std::move(label);
    x.key = std::move(key);
    x.restart = restart;
    x.always_in_file = always_in_file;
    x.choices = std::move(choices);
    x.default_choice = def;
    x.help = std::move(help);
    settings.push_back(std::move(x));
  };

  auto on_off = [] {
    return std::vector<Choice>{C("Off", "false", "false"), C("On", "true", "true")};
  };

  // Hide inert MSAA row: HexaEngine renders single-sampled (1x) in Majin, so msaa_level has no effect.
  settings.erase(std::remove_if(settings.begin(), settings.end(),
                                [](const Setting& row) { return row.key == "msaa_level"; }),
                 settings.end());

  // Update Switch default markers on existing base rows so Reset/Highlight match Majin's defaults.
  // Note: base rows in game_menu.cpp use {On=0, Off=1} for on_off() booleans.
  for (Setting& row : settings) {
    if (row.key == "banjo_renut_render_height_handheld") {
      row.default_choice = 3;  // 1152x648
    } else if (row.key == "banjo_renut_dynamic_resolution_handheld") {
      row.default_choice = 0;  // On (540p-648p)
    } else if (row.key == "banjo_renut_render_height_docked") {
      row.default_choice = 0;  // 1280x720
    } else if (row.key == "banjo_renut_dynamic_resolution_docked") {
      row.default_choice = 1;  // Off
    } else if (row.key == "banjo_renut_smaa") {
      row.default_choice = 0;  // On
    }
  }

  add("Depth of Field", "majin_dof", false, on_off(), 1,
      "Depth of Field blur pass. On by default with Switch handheld DRS (540p-648p); Off saves ~2 ms GPU.");

  add("Glare & Bloom", "majin_bloom", false,
      {C("Off", "0.000000", "0.0"), C("Low", "0.500000", "0.5"), C("Balanced", "0.800000", "0.8"),
       C("Full", "1.000000", "1.0")},
      2, "Soft glare and specular bloom intensity (Balanced 0.8x default; Off saves ~5 ms GPU).");

  add("Bloom Star Streaks", "majin_bloom_stars", false, on_off(), 0,
      "Directional starburst streaks inside Glare & Bloom. Off by default on Switch to skip 12-18 extra GPU passes.",
      /*always_in_file=*/false);

  add("Sun God-Rays", "majin_tyndall", false, on_off(), 0,
      "Volumetric sun god-rays filter (Tyndall). Off by default on Switch for extra GPU headroom.",
      /*always_in_file=*/false);

  add("Ambient Dust & Smoke", "majin_tepeu_ambient_vfx", false, on_off(), 0,
      "Ambient dust, smoke, and ash particles around Tepeu. Off by default on Switch for a cleaner image (Area 2 rain stays intact).");

  add("Ground Foliage", "majin_foliage_density", false,
      {C("Off", "0.000000", "0.0"), C("25%", "0.250000", "0.25"), C("50%", "0.500000", "0.5"),
       C("100%", "1.000000", "1.0")},
      0, "Density of instanced ground grass, plants, and undergrowth bushes (Off by default to remove pop-in and save GPU; preserves tree canopies and architecture).");

  add("Draw Distance", "majin_draw_distance_scale", false,
      {C("50%", "0.500000", "0.5"), C("65%", "0.650000", "0.65"), C("70%", "0.700000", "0.7"),
       C("75%", "0.750000", "0.75"), C("85%", "0.850000", "0.85"), C("100%", "1.000000", "1.0")},
      2, "World object and shadow cascade distance multiplier (70% default handheld; 100% = vanilla).");

  add("Camera FOV", "majin_fov_scale", false,
      {C("0.80x", "0.800000", "0.8"), C("0.85x", "0.850000", "0.85"), C("0.90x", "0.900000", "0.9"),
       C("0.95x", "0.950000", "0.95"), C("1.00x (Original)", "1.000000", "1.0")},
      0, "Camera field of view and synced frustum/shadow culling scale (0.80x Switch handheld default; max 1.00x original).");

  add("Button Prompts", "majin_button_prompts", false,
      {Q("Switch (Auto)", "switch"), Q("Switch (Letters)", "switch_letters"),
       Q("Switch (Position)", "switch_position"), Q("Xbox 360", "original")},
      0, "Kenney.nl Nintendo Switch button prompts (Auto mirrors Xbox layout: Letters vs Position), or original Xbox 360 icons.");

  add("Skip Intro Logos", "majin_skip_intro_logos", true, on_off(), 1,
      "Skip publisher and developer logo movies at startup and go straight to the title screen.");

  add("Text Language", "majin_text_language", true, MakeLanguageChoices(), 0,
      "Override in-game text/UI language independently from voice language (Auto follows System/Language).",
      /*always_in_file=*/false);

  add("Voice Language", "majin_audio_language", true, MakeLanguageChoices(), 0,
      "Override spoken voice language independently from text/UI language (Auto follows Text Language).",
      /*always_in_file=*/false);
}

}  // namespace

void RegisterGameMenuRows() {
  blur::SetGameMenuRows(&AppendMajinRows);
}

}  // namespace majin
