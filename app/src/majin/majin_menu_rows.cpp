// SPDX-License-Identifier: GPL-3.0-only
// majistic-nx: Majin-specific rows appended to the in-game Settings menu (game_menu.h).

#include "majin_menu_rows.h"
#include "../game_menu.h"

#include <rex/cvar.h>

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

  // Update Switch default markers on existing base rows so Reset/Highlight match Majin's defaults.
  for (Setting& row : settings) {
    if (row.key == "banjo_renut_render_height_handheld") {
      row.default_choice = 0;  // 960x540
    } else if (row.key == "banjo_renut_render_height_docked") {
      row.default_choice = 0;  // 1280x720
    } else if (row.key == "banjo_renut_dynamic_resolution_docked") {
      row.default_choice = 1;  // Off
    } else if (row.key == "banjo_renut_smaa") {
      row.default_choice = 1;  // Off
    }
  }

  add("Depth of Field", "majin_dof", false, on_off(), 0,
      "Depth of Field blur pass. Off by default on Switch to save GPU time at stock clocks.");

  add("Glare & Bloom", "majin_bloom", false, on_off(), 0,
      "Glare and specular bloom pass. Off by default on Switch to save GPU time at stock clocks.");

  add("Sun God-Rays", "majin_tyndall", false, on_off(), 1,
      "Volumetric sun god-rays filter (Tyndall). Turn Off for extra GPU headroom in bright outdoor areas.",
      /*always_in_file=*/false);

  add("Draw Distance", "majin_draw_distance_scale", false,
      {C("50%", "0.500000", "0.5"), C("65%", "0.650000", "0.65"), C("70%", "0.700000", "0.7"),
       C("75%", "0.750000", "0.75"), C("85%", "0.850000", "0.85"), C("100%", "1.000000", "1.0")},
      2, "Foliage, object, and shadow cascade distance multiplier (70% default handheld; 100% = vanilla).");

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
