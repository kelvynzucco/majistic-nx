// blur-nx (2026-11-18): the game menu (game_menu.h).
#include "game_menu.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <system_error>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/platform.h>
#include <rex/runtime.h>
#include <rex/string.h>
#include <rex/system/achievement_manager.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/image_decode.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/immediate_drawer.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/overlay/achievement_icon_cache.h>

#include "game_menu_fonts.h"
#include "game_menu_text.h"  // blur-nx (2026-11-18): the menu's text in the Xbox 360's twelve languages
#include "majin/majin_github_icon.inc"  // majistic-nx (Stage 8.1): 64x64 white-alpha GitHub Mark PNG
extern "C" const char* RexAppBuildStamp(void);
#if BANJO_RENUT_RENDERER
namespace renut::gpu {
std::string OverlayDiag();  // port 436 (Theft4-NX's U21): overlay/overlay_drawer.cpp, the presents that drew the menus
}  // namespace renut::gpu
#endif

#include <rex/system/flags.h>              // rex::system::EffectiveLanguage
#include <rex/system/util/xdbf_utils.h>    // the game's own languages (its XDBF)  // blur-nx (2026-11-18): Dear ImGui's misc/fonts, embedded by CMake (app/CMakeLists.txt)

#if REX_PLATFORM_SWITCH
#include <rex/input/switch/switch_input_driver.h>  // rex::input::nx::RebuildButtonMaps

// libnx's shared font service (switch.h is not included: its types clash with the SDK's). pl.h's PlFontData.
extern "C" {
struct BlurPlFontData {
  uint32_t type, offset, size;
  void* address;
};
uint32_t plInitialize(int service_type);
uint32_t plGetSharedFontByType(BlurPlFontData* font, int shared_font_type);
int RexSwitchApplyFourCoreMode(int on);  // threading_switch.cpp: the forwarder's NPDM written or removed
}
#endif

// blur-nx (2026-11-18): the menu's colour and font, both at once (the font: the atlas made again between frames).
REXCVAR_DEFINE_STRING(menu_color, "Green", "UI",
                      "The game menu's colour: Green, Yellow, Red, Blue, Purple, Pink, Orange, White or Rainbow");
REXCVAR_DEFINE_STRING(menu_font, "System", "UI",
                      "The game menu's font: System (the console's own), Pixel (the debug overlay's ProggyTiny), "
                      "Roboto, Karla or Cousine. The menu changes it at once (the ImGui drawer's RequestFontRebuild)");
// Port 180 (the user, 2026-11-18: the black background's opacity as an option, in the toml and in the menu under the
// font and the colour): the window's black, read at every frame.
REXCVAR_DEFINE_INT32(menu_background_opacity, 80, "UI",
                     "The game menu's black background, in percent opaque: 0 (the game shows through) to 100; 80 by "
                     "default (the user's choice; the menu's first look was 97). The menu changes it at once");

// blur_keys.cpp: the frame cap from the next frame, and the one in force.
void BlurSetFrameCapLive(int fps);
int BlurFrameCapNow();

namespace blur {

// banjo-nx (2026-11-19): a game's own Settings rows (game_menu.h, SetGameMenuRows).
static GameMenuRowsHook g_game_rows = nullptr;
void SetGameMenuRows(GameMenuRowsHook hook) { g_game_rows = hook; }

namespace {

// ---- Fonts ----------------------------------------------------------------------------------------------------------

ImFont* g_font_small = nullptr;       // for a 720-line display
ImFont* g_font_large = nullptr;       // for a 1080-line one
ImFont* g_font_small_text = nullptr;  // their smaller text (help, descriptions, the footer): baked at its own size, as
ImFont* g_font_large_text = nullptr;  // the Switch's drawer has a fixed atlas (another size would be scaled, blurred)

// Only a font of this context's atlas (the PC draws the app's dialogs with Renut's own ImGui context).
ImFont* InAtlas(const ImGuiIO& io, ImFont* font) {
  return font && io.Fonts && io.Fonts->Fonts.contains(font) ? font : nullptr;
}
ImFont* MenuFont(const ImGuiIO& io) { return InAtlas(io, io.DisplaySize.y > 900.0f ? g_font_large : g_font_small); }
// The sizes the fonts are drawn at (the bakes' own, but for Japanese and Chinese, baked at the 720-line sizes only).
float g_size_main[2] = {22.0f, 33.0f};
float g_size_text[2] = {18.0f, 27.0f};
bool g_cjk_sizes_once = false;
float MenuFontSize(const ImGuiIO& io) { return g_size_main[io.DisplaySize.y > 900.0f ? 1 : 0]; }

// The smaller text's font and size this frame (OnDraw sets them): its own font, else the current one at 0.8.
ImFont* g_text_font = nullptr;
float g_text_size = 0.0f;
void PickTextFont(const ImGuiIO& io) {
  ImFont* own = InAtlas(io, io.DisplaySize.y > 900.0f ? g_font_large_text : g_font_small_text);
  g_text_font = own ? own : ImGui::GetFont();
  g_text_size = own ? g_size_text[io.DisplaySize.y > 900.0f ? 1 : 0] : ImGui::GetFontSize() * 0.8f;
}
ImVec2 TextSize(const char* text, float wrap = 0.0f) {
  return g_text_font->CalcTextSizeA(g_text_size, FLT_MAX, wrap, text);
}

// ---- The menu's language ----

int g_lang = 0;  // kMenuTextTable's row in use

const char* Tr(int id) {
  const char* s = kMenuTextTable[g_lang][id];
  return s ? s : kMenuTextTable[0][id];
}
std::string TrS(int id, const char* a) {
  char b[640];
  std::snprintf(b, sizeof(b), Tr(id), a);
  return b;
}
std::string TrD(int id, int a) {
  char b[640];
  std::snprintf(b, sizeof(b), Tr(id), a);
  return b;
}
std::string TrSD(int id, const char* a, int d) {
  char b[640];
  std::snprintf(b, sizeof(b), Tr(id), a, d);
  return b;
}
std::string TrDD(int id, int a, int d) {
  char b[640];
  std::snprintf(b, sizeof(b), Tr(id), a, d);
  return b;
}

// XLanguage (1 English ... 12 Russian) to the table's row.
int RowOfXLanguage(uint32_t x) {
  static const int kRows[] = {0, 0, 8, 2, 1, 4, 3, 9, 11, 7, 10, 5, 6};
  return x < std::size(kRows) ? kRows[x] : 0;
}

// The Switch button names the file writes, as the menu shows them.
std::string ButtonName(const std::string& raw) {
  if (raw == "PLUS") return "+";
  if (raw == "MINUS") return "-";
  if (raw == "LSTICK") return Tr(C_LSTICK);
  if (raw == "RSTICK") return Tr(C_RSTICK);
  if (raw == "UP") return Tr(C_DPAD_UP);
  if (raw == "DOWN") return Tr(C_DPAD_DOWN);
  if (raw == "LEFT") return Tr(C_DPAD_LEFT);
  if (raw == "RIGHT") return Tr(C_DPAD_RIGHT);
  if (raw == "NONE") return Tr(C_NONE);
  return raw;
}

// ---- Colours: green and black ---------------------------------------------------------------------------------------

const ImVec4 kBlack(0.012f, 0.020f, 0.014f, 0.97f);
const ImVec4 kText(0.880f, 1.000f, 0.900f, 1.00f);
const ImVec4 kTextDim(0.500f, 0.660f, 0.540f, 1.00f);
const ImVec4 kWarn(1.000f, 0.720f, 0.180f, 1.00f);  // the four-core option's warning, and its Off

// blur-nx (2026-11-18, the user: "add a colour change option for the menu UI yellow, red, green, blue, purple, pink,
// orange, white, and rainbow ... the current green should be default"): menu_color. The accent and its shades, set at
// every frame (Rainbow turns through the hues every 12 s); Green is the first menu's colours exactly.
ImVec4 kAccent(0.200f, 0.930f, 0.420f, 1.00f);
ImVec4 kAccentDim(0.090f, 0.420f, 0.190f, 1.00f);
ImVec4 kAccentDark(0.050f, 0.230f, 0.105f, 1.00f);
ImVec4 kPanel(0.030f, 0.060f, 0.038f, 1.00f);
ImVec4 kPending(0.780f, 0.960f, 0.350f, 1.00f);  // a * setting's value for the next start
bool g_rainbow = false;
float g_rainbow_hue = 0.0f;

ImVec4 Hue(float h, float s = 0.72f, float v = 0.97f) {
  ImVec4 c(0, 0, 0, 1);
  ImGui::ColorConvertHSVtoRGB(h - std::floor(h), s, v, c.x, c.y, c.z);
  return c;
}

void SetTheme(const std::string& name, double time) {
  struct Named {
    const char* name;
    float r, g, b;
  };
  static const Named kNamed[] = {
      {"Yellow", 0.98f, 0.86f, 0.20f}, {"Red", 0.96f, 0.27f, 0.25f},    {"Blue", 0.27f, 0.56f, 1.00f},
      {"Purple", 0.67f, 0.42f, 1.00f}, {"Pink", 1.00f, 0.44f, 0.76f},   {"Orange", 1.00f, 0.58f, 0.17f},
      {"White", 0.93f, 0.93f, 0.93f},
  };
  g_rainbow = rex::string::compare_case(name.c_str(), "Rainbow") == 0;
  ImVec4 a(0.200f, 0.930f, 0.420f, 1.0f);
  bool green = !g_rainbow;
  if (g_rainbow) {
    g_rainbow_hue = float(std::fmod(time / 12.0, 1.0));
    a = Hue(g_rainbow_hue);
  } else {
    for (const Named& n : kNamed)
      if (rex::string::compare_case(name.c_str(), n.name) == 0) {
        a = ImVec4(n.r, n.g, n.b, 1.0f);
        green = false;
      }
  }
  if (green) {  // the default: the first menu's own colours
    kAccent = ImVec4(0.200f, 0.930f, 0.420f, 1.00f);
    kAccentDim = ImVec4(0.090f, 0.420f, 0.190f, 1.00f);
    kAccentDark = ImVec4(0.050f, 0.230f, 0.105f, 1.00f);
    kPanel = ImVec4(0.030f, 0.060f, 0.038f, 1.00f);
    kPending = ImVec4(0.780f, 0.960f, 0.350f, 1.00f);
    return;
  }
  auto scale = [&](float f, float base) { return ImVec4(a.x * f + base, a.y * f + base, a.z * f + base, 1.0f); };
  kAccent = a;
  kAccentDim = scale(0.45f, 0.0f);
  kAccentDark = scale(0.24f, 0.0f);
  kPanel = scale(0.06f, 0.015f);
  kPending = ImVec4(a.x * 0.5f + 0.5f, a.y * 0.5f + 0.5f, a.z * 0.5f + 0.38f, 1.0f);  // lighter
}

ImU32 U32(const ImVec4& c, float alpha = 1.0f) { return ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w * alpha)); }

// Port 180: the window's black at menu_background_opacity (0-100 %; 80 by default, kBlack's own alpha was 0.97).
ImVec4 BackgroundBlack() {
  const int percent = std::clamp(int(REXCVAR_GET(menu_background_opacity)), 0, 100);
  return ImVec4(kBlack.x, kBlack.y, kBlack.z, float(percent) / 100.0f);
}

// ---- The player's file, key by key ----------------------------------------------------------------------------------

struct FileEdit {
  std::string key;
  bool remove = false;
  std::string toml;
};

std::string Trim(const std::string& s) {
  size_t a = s.find_first_not_of(" \t");
  size_t b = s.find_last_not_of(" \t\r");
  return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

bool LineIsKey(const std::string& line, const std::string& key) {
  const std::string t = Trim(line);
  if (t.size() <= key.size() || t.compare(0, key.size(), key) != 0)
    return false;
  size_t i = key.size();
  while (i < t.size() && (t[i] == ' ' || t[i] == '\t'))
    ++i;
  return i < t.size() && t[i] == '=';
}

bool IsTableLine(const std::string& line, std::string* name) {
  const std::string t = Trim(line);
  if (t.size() < 3 || t.front() != '[' || t.back() != ']')
    return false;
  if (name)
    *name = t.substr(1, t.size() - 2);
  return true;
}

// Each key set (its line replaced, or added at the end of its part) or removed; the rest of the file as it was. A map key
// (input_p1_a) goes in its table ([input_p1] a = ...) when the file has that table, as the shipped files did.
bool UpdateConfigFile(const std::filesystem::path& path, const std::vector<FileEdit>& edits) {
  std::string text;
  {
    std::ifstream in(path, std::ios::binary);
    if (in)
      text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  }
  const bool crlf = text.find("\r\n") != std::string::npos;
  std::vector<std::string> lines;
  {
    size_t start = 0;
    while (start < text.size()) {
      size_t end = text.find('\n', start);
      if (end == std::string::npos)
        end = text.size();
      std::string line = text.substr(start, end - start);
      if (!line.empty() && line.back() == '\r')
        line.pop_back();
      lines.push_back(std::move(line));
      start = end + 1;
    }
  }
  for (const FileEdit& e : edits) {
    std::string table, sub = e.key;
    if (e.key.rfind("input_p", 0) == 0 && e.key.size() > 9 && e.key[8] == '_') {
      const std::string want = e.key.substr(0, 8);
      for (const std::string& l : lines) {
        std::string name;
        if (IsTableLine(l, &name) && name == want) {
          table = want;
          sub = e.key.substr(9);
          break;
        }
      }
    }
    // The part: the top (before the first table), or the table's lines.
    size_t begin = 0, end = lines.size();
    if (table.empty()) {
      for (size_t i = 0; i < lines.size(); ++i)
        if (IsTableLine(lines[i], nullptr)) {
          end = i;
          break;
        }
    } else {
      for (size_t i = 0; i < lines.size(); ++i) {
        std::string name;
        if (IsTableLine(lines[i], &name) && name == table) {
          begin = i + 1;
          end = lines.size();
          for (size_t j = begin; j < lines.size(); ++j)
            if (IsTableLine(lines[j], nullptr)) {
              end = j;
              break;
            }
          break;
        }
      }
    }
    bool found = false;
    for (size_t i = begin; i < end; ++i) {
      if (!LineIsKey(lines[i], sub))
        continue;
      found = true;
      if (e.remove)
        lines.erase(lines.begin() + long(i));
      else
        lines[i] = sub + " = " + e.toml;
      break;
    }
    if (!found && !e.remove) {
      size_t at = end;
      while (at > begin && Trim(lines[at - 1]).empty())
        --at;
      lines.insert(lines.begin() + long(at), sub + " = " + e.toml);
    }
  }
  std::string out;
  for (const std::string& l : lines) {
    out += l;
    out += crlf ? "\r\n" : "\n";
  }
  std::filesystem::path temporary = path;
  temporary += ".tmp";
  {
    std::ofstream o(temporary, std::ios::binary | std::ios::trunc);
    if (!o)
      return false;
    o.write(out.data(), std::streamsize(out.size()));
    if (!o.good())
      return false;
  }
  std::error_code ec;
  std::filesystem::remove(path, ec);  // the Switch's file system renames onto no existing file
  std::filesystem::rename(temporary, path, ec);
  return !ec;
}

// ---- The settings ---------------------------------------------------------------------------------------------------

using Setting = GameMenuDialog::Setting;
using Choice = GameMenuDialog::Choice;

Choice C(std::string label, std::string raw, std::string toml) { return {std::move(label), std::move(raw), std::move(toml)}; }
Choice Q(std::string label, std::string raw) {  // a string key: quoted in the file
  std::string toml = "\"" + raw + "\"";
  return {std::move(label), std::move(raw), std::move(toml)};
}
std::vector<Choice> OnOff() { return {C("On", "true", "true"), C("Off", "false", "false")}; }

std::vector<Setting> MakeSettings(const std::string& file) {
  std::vector<Setting> s;
  auto add = [&](int label, std::string key, bool restart, std::vector<Choice> choices, int def, std::string help,
                 bool always_in_file = true) {
    // renut-ultimate (2026-11-19, port 189; sasrt-nx's): no row for a key this build does not define (Katamari's
    // frame_cap in a port that took app/src/katamari_keys.cpp out; four_core_mode and the Joy-Con keys off the Switch),
    // so a port needs no edit here. The file keeps any such line as it is.
    if (!rex::cvar::GetFlagInfo(key))
      return;
    Setting x;
    x.label = Tr(label);
    x.key = std::move(key);
    x.restart = restart;
    x.choices = std::move(choices);
    x.default_choice = def;
    x.help = std::move(help);
    x.always_in_file = always_in_file;
    s.push_back(std::move(x));
  };
  auto on_off = [] { return std::vector<Choice>{C(Tr(C_ON), "true", "true"), C(Tr(C_OFF), "false", "false")}; };
  // The languages by their own names (the file's value in English).
  std::vector<Choice> languages = {Q(Tr(C_SYSTEM), "System")};
  for (int i = 0; i < kMenuLanguages; ++i)
    languages.push_back(Q(kMenuLanguageNames[i], kMenuLanguageKeys[i]));
  add(T_LANGUAGE, "language", true, languages, 0, Tr(H_LANGUAGE));
  add(T_FRAMERATE, "frame_cap", false, {Q("30 fps", "30"), Q("60 fps", "60"), Q(Tr(C_OFF), "Off")}, 0,
      Tr(H_FRAMERATE));
  add(T_FPS_COUNTER, "banjo_show_fps", false, on_off(), 0, Tr(H_FPS_COUNTER));
  add(T_HANDHELD, "banjo_renut_render_height_handheld", false,
      {C("960x540", "540", "540"), C("1024x576", "576", "576"), C("1088x612", "612", "612"),
       C("1152x648", "648", "648"), C("1216x684", "684", "684"), C("1280x720", "720", "720")},
      5, Tr(H_HANDHELD));
  // rr6-nx (2026-11-22, the user: "a separate toggle for handheld and docked dynamic resolution"): each mode's switch
  // under its fixed resolution; the help says its range (banjo_renut_dynamic_*_low / _high, as set).
  const auto lines = [](const char *key) { return std::atoi(rex::cvar::GetFlagByName(key).c_str()); };
  add(T_DYN_HANDHELD, "banjo_renut_dynamic_resolution_handheld", false, on_off(), 1,
      TrDD(H_DYN_HANDHELD, lines("banjo_renut_dynamic_handheld_low"), lines("banjo_renut_dynamic_handheld_high")));
  add(T_DOCKED, "banjo_renut_render_height_docked", false,
      {C("1280x720", "720", "720"), C("1408x792", "792", "792"), C("1536x864", "864", "864"),
       C("1600x900", "900", "900"), C("1664x936", "936", "936"), C("1728x972", "972", "972"),
       C("1792x1008", "1008", "1008"), C("1920x1080", "1080", "1080")},
      5, Tr(H_DOCKED));
  add(T_DYN_DOCKED, "banjo_renut_dynamic_resolution_docked", false, on_off(), 0,
      TrDD(H_DYN_DOCKED, lines("banjo_renut_dynamic_docked_low"), lines("banjo_renut_dynamic_docked_high")));
  // ssasr-nx (2026-11-28, the user: "could we also add an option in the games config in game menu to adjust the gamma
  // or something like that because it's so bright"): ssasr_brightness (present.cpp), -5 darker to +3 brighter, live.
  // Only where the key is defined (the add above skips it elsewhere).
  {
    std::vector<Choice> steps;
    for (int b = -5; b <= 3; ++b)
      steps.push_back(C(b > 0 ? "+" + std::to_string(b) : std::to_string(b), std::to_string(b), std::to_string(b)));
    add(T_BRIGHTNESS, "ssasr_brightness", false, std::move(steps), 5, Tr(H_BRIGHTNESS));  // 0
  }
  add(T_SMAA, "banjo_renut_smaa", false, on_off(), 0, Tr(H_SMAA));
  // majistic-nx: MSAA stays OFF by default (1x) to protect stock-clock 30 FPS.
  constexpr int kMsaaDefault = 0;
  add(T_MSAA, "msaa_level", false, {C(Tr(C_OFF), "1", "1"), C("2x", "2", "2"), C("4x", "4", "4")}, kMsaaDefault,
      Tr(H_MSAA));
  // blur-nx (2026-11-18, the user: "make 4 core mode an option ... on by default and a warning that it is highly
  // reccomended to be left on").
  add(T_FOURCORE, "four_core_mode", true, on_off(), 0, Tr(H_FOURCORE));
  // blur-nx (2026-11-18, the user's requests): the menu's colour and font, both at once.
  add(T_MENUCOLOR, "menu_color", false,
      {Q(Tr(C_GREEN), "Green"), Q(Tr(C_YELLOW), "Yellow"), Q(Tr(C_RED), "Red"), Q(Tr(C_BLUE), "Blue"),
       Q(Tr(C_PURPLE), "Purple"), Q(Tr(C_PINK), "Pink"), Q(Tr(C_ORANGE), "Orange"), Q(Tr(C_WHITE), "White"),
       Q(Tr(C_RAINBOW), "Rainbow")},
      0, Tr(H_MENUCOLOR));
  for (Setting& x : s)  // the render targets are made anew for these: once, when the menu closes
    if (x.key == "banjo_renut_render_height_handheld" || x.key == "banjo_renut_render_height_docked" ||
        x.key == "banjo_renut_dynamic_resolution_handheld" || x.key == "banjo_renut_dynamic_resolution_docked" ||
        x.key == "msaa_level")
      x.apply_on_close = true;
  add(T_MENUFONT, "menu_font", false,
      {Q(Tr(C_SYSTEM), "System"), Q(Tr(C_PIXEL), "Pixel"), Q("Roboto", "Roboto"), Q("Karla", "Karla"),
       Q("Cousine", "Cousine")},
      0, Tr(H_MENUFONT));
  // Port 180 (the user, 2026-11-18): menu_background_opacity, under the colour and the font; Right: more solid.
  {
    std::vector<Choice> opacity;
    for (int p = 0; p <= 100; p += 10)
      opacity.push_back(C(std::to_string(p) + " %", std::to_string(p), std::to_string(p)));
    add(T_MENUOPACITY, "menu_background_opacity", false, std::move(opacity), 8, Tr(H_MENUOPACITY));  // 80 %
  }
  if (g_game_rows)  // banjo-nx (2026-11-19): the game's own rows (game_menu.h)
    g_game_rows(s, g_lang, file);
  // majistic-nx (Stage 8.1): Clean Exit row at the bottom of Settings (2-step confirm, saves majin.toml first).
  {
    Setting exit_row;
    exit_row.label = Tr(T_EXIT_GAME);
    exit_row.key = "#exit";
    exit_row.choices = {C(Tr(R_EXIT_PRESS), "", "")};
    exit_row.help = Tr(H_EXIT_GAME);
    s.push_back(std::move(exit_row));
  }
  return s;
}

struct XboxButton {
  const char* label;      // as it is (A, LB, ...), or
  int label_id;           // the table's (-1: none)
  const char* suffix;     // input_pN_<suffix>
  const char* by_letter;  // the default Switch button (as the file names it), by letter / by position
  const char* by_position;
};
const XboxButton kXboxButtons[] = {
    {"A", -1, "a", "A", "B"},
    {"B", -1, "b", "B", "A"},
    {"X", -1, "x", "X", "Y"},
    {"Y", -1, "y", "Y", "X"},
    {"LB", -1, "lb", "L", "L"},
    {"RB", -1, "rb", "R", "R"},
    {"LT", -1, "lt", "ZL", "ZL"},
    {"RT", -1, "rt", "ZR", "ZR"},
    {nullptr, X_START, "start", "PLUS", "PLUS"},
    {nullptr, X_BACK, "back", "MINUS", "MINUS"},
    {nullptr, X_LS, "ls", "LSTICK", "LSTICK"},
    {nullptr, X_RS, "rs", "RSTICK", "RSTICK"},
    {nullptr, C_DPAD_UP, "up", "UP", "UP"},
    {nullptr, C_DPAD_DOWN, "down", "DOWN", "DOWN"},
    {nullptr, C_DPAD_LEFT, "left", "LEFT", "LEFT"},
    {nullptr, C_DPAD_RIGHT, "right", "RIGHT", "RIGHT"},
};
constexpr const char* kResetKey = "#reset";
constexpr const char* kExitKey = "#exit";

struct CreditEntry {
  bool is_section;
  const char* title;
  const char* detail;
};

constexpr CreditEntry kCreditsEntries[] = {
    {true, "Port & Maintenance", nullptr},
    {false, "kelvynzucco (Majistic NX)",
     "Nintendo Switch port (PAL 0.0.0.3), HexaEngine relief & visual hooks (DoF, Bloom, Tyndall, Foliage, Draw Distance, Camera FOV & Frustum sync), Save fix, Switch prompts integration, DRS/SMAA & LTO+PGO tuning."},
    {false, "majistic-recomp",
     "PAL 0.0.0.3 function analysis seeds, dispatch tables, shader container sources, and HexaEngine reverse-engineering reference."},

    {true, "Recompilation & Switch Architecture", nullptr},
    {false, "renut_nx_ultimate_base & renut-nx (ChanseyIsTheBest)",
     "Switch port base, SDK fork, plume deko3d backend, shader passes, CPU rounds, in-game menu, profiler & PGO pipeline (banjo-nx, sa2-nx, futari-nx, culdcept-nx, rr6-nx, sasrt-nx, blur-nx, peggle2-nx, deadpool-nx)."},
    {false, "ReXGlue SDK v0.10.0 (Tom Clay) & Xenia (Ben Vanik & contributors)",
     "Xbox 360 PowerPC static recompilation, kernel & audio emulation (BSD-3-Clause)."},
    {false, "reNut (masterspike52 & reNut)",
     "Direct3D9-level graphics renderer adapted for Nintendo Switch."},
    {false, "XenosRecomp / reblue-XenosRecomp (hedge-dev & contributors)",
     "Xbox 360 Xenos shader microcode to HLSL translator (MIT)."},
    {false, "Upstream Switch Ports & Community Research",
     "nfsmw-nx (StevensND), masseffect-nx (NebadasSwifty), NFSMW-Recompiled (madelrandel-blip), Ridge Racer 6 Recomp (Sirhalo23), plus ideas from ds2-nx (VasilkovND), Budokai3-nx (ramonDias07), Dunwall (VibePorter), naruto-rise-of-a-ninja-nx (malinkin-s), condemnedCOx360-Port-Switch (ipungsx), usf4-nx (Thorhax)."},

    {true, "Graphics, Shaders & Switch Toolchain", nullptr},
    {false, "devkitPro (devkitA64, libnx, deko3d, switch-tools)",
     "Nintendo Switch AArch64 toolchain, Horizon OS runtime, deko3d Maxwell GPU API & NRO packaging."},
    {false, "plume & deko3d Backend",
     "Low-level graphics abstraction layer and Nintendo Switch deko3d backend (MIT)."},
    {false, "uam (with SwitchWakerHD patches & Mesa components)",
     "Maxwell / GM20B shader compiler producing precompiled Switch DKSH binaries (zlib / MIT / MPL-2.0)."},
    {false, "Shader & Anti-Aliasing Stack",
     "SPIRV-Cross, DXC, glslang, SPIRV-Tools, SPIRV-Headers, Vulkan-Headers, Vulkan Memory Allocator, SMAA."},

    {true, "UI, Prompts, Fonts & System Integration", nullptr},
    {false, "Kenney.nl Input Prompts 1.5A (CC0 1.0 Public Domain)",
     "Nintendo Switch button prompt icons with live Letters / Position layout sync."},
    {false, "Dear ImGui (Omar Cornut & contributors)",
     "In-game settings menu, achievements viewer, FPS/frametime HUD & overlays (MIT)."},
    {false, "Menu Fonts",
     "Nintendo Switch System Font, ProggyTiny (Tristan Grimmer), Roboto (Christian Robertson), Karla (Jonathan Pinhorn), Cousine (Steve Matteson)."},
    {false, "SaltyNX & Reverse-NX Integration",
     "Live FPS/resolution publishing and handheld/docked mode detection."},

    {true, "Libraries & Codecs", nullptr},
    {false, "Audio & Video Codecs",
     "FFmpeg (libavcodec, libavutil, switch-ffmpeg with averne's nvtegra backend), libopus, XMA2 decoder."},
    {false, "Compression & Archiving",
     "libmspack (Stuart Caie), LZ4 1.10 (Yann Collet), ZXC 0.15 (Bertrand Lebonnois), rapidhash (Nicolas De Carli), zlib, Zstandard."},
    {false, "Core C++ Libraries",
     "xxHash, SIMDe, fmt, spdlog, toml++, o1heap, utfcpp, CLI11, SDL3 (PC builds)."},

    {true, "License & Trademarks", nullptr},
    {false, "Open-Source Licenses (GPL-3.0 & Third-Party)",
     "Zero copyrighted game assets are distributed with this port. Full notices in LICENSE, THIRD_PARTY_NOTICES.md and LICENSES/."},
    {false, "Trademarks",
     "Majin and the Forsaken Kingdom is a trademark of Bandai Namco Entertainment / Game Republic. Nintendo Switch is a trademark of Nintendo. Xbox 360 is a trademark of Microsoft. Not affiliated with or endorsed by any of them."},
};

int CreditsSelectableCount() {
  int n = 0;
  for (const CreditEntry& e : kCreditsEntries)
    if (!e.is_section)
      ++n;
  return n;
}

const char* XboxButtonName(const XboxButton& b) { return b.label ? b.label : Tr(b.label_id); }

const XboxButton* FindXboxButtonByKey(const std::string& key) {
  if (key.rfind("input_p1_", 0) != 0)
    return nullptr;
  const std::string suffix = key.substr(9);
  for (const XboxButton& b : kXboxButtons)
    if (suffix == b.suffix)
      return &b;
  return nullptr;
}

std::vector<Setting> MakeControls(const std::string& file) {
  std::vector<Setting> s;
  auto add_opt = [&](std::string label, std::string key, std::vector<Choice> choices, int def, std::string help,
                     bool always_in_file = true) {
    if (!rex::cvar::GetFlagInfo(key))
      return;
    Setting x;
    x.label = std::move(label);
    x.key = std::move(key);
    x.restart = false;
    x.always_in_file = always_in_file;
    x.choices = std::move(choices);
    x.default_choice = def;
    x.help = std::move(help);
    s.push_back(std::move(x));
  };
  auto on_off = [] { return std::vector<Choice>{C(Tr(C_ON), "true", "true"), C(Tr(C_OFF), "false", "false")}; };

  // General controller & prompt settings consolidated into the single Controls tab (Majin is 1-player, and
  // input_shared_assignment merges all connected Switch controllers into Player 1).
  add_opt(Tr(T_RUMBLE), "input_rumble", on_off(), 0, Tr(H_RUMBLE), /*always_in_file=*/false);
  add_opt(Tr(T_XBOXLAYOUT), "input_xbox_layout", on_off(), 1, Tr(H_XBOXLAYOUT));
  add_opt("Button Prompts", "majin_button_prompts",
          {Q("Switch (Auto)", "switch"), Q("Switch (Letters)", "switch_letters"),
           Q("Switch (Position)", "switch_position"), Q("Xbox 360", "original")},
          0,
          "Kenney.nl Nintendo Switch button prompts (Auto mirrors Xbox layout: Letters vs Position), or original Xbox "
          "360 icons.");
  add_opt(Tr(T_MENUBUTTONS), "input_menu_combo",
          {Q("A+B+X+Y+L+R", "A+B+X+Y+L+R"), Q("L+R+(-)", "L+R+MINUS"), Q("L+R+(+)", "L+R+PLUS"),
           Q("ZL+ZR+(-)", "ZL+ZR+MINUS"), Q(Tr(C_STICKS), "LSTICK+RSTICK")},
          1, TrS(H_MENUBUTTONS, file.c_str()));

  std::vector<Choice> buttons = {Q(Tr(C_DEFAULT), "")};
  for (const char* raw : {"A", "B", "X", "Y", "L", "R", "ZL", "ZR", "PLUS", "MINUS", "LSTICK", "RSTICK", "UP", "DOWN",
                          "LEFT", "RIGHT", "SL", "SR", "NONE"})
    buttons.push_back(Q(ButtonName(raw), raw));
  for (const XboxButton& b : kXboxButtons) {
    Setting x;
    x.label = std::string("Xbox ") + XboxButtonName(b);
    x.key = std::string("input_p1_") + b.suffix;
    x.restart = false;
    x.always_in_file = false;
    x.choices = buttons;
    x.default_choice = 0;
    x.help = TrSD(H_CONTROL, XboxButtonName(b), 1);
    s.push_back(std::move(x));
  }
  Setting reset;
  reset.label = Tr(R_RESET);
  reset.key = kResetKey;
  reset.choices = {C(Tr(R_PRESS), "", "")};
  reset.help = TrD(H_RESET, 1);
  s.push_back(std::move(reset));
  return s;
}

int FindChoice(const Setting& s, const std::string& raw) {
  for (size_t i = 0; i < s.choices.size(); ++i)
    if (rex::string::compare_case(s.choices[i].raw.c_str(), raw.c_str()) == 0)
      return int(i);
  return -1;
}

std::string CurrentRaw(const Setting& s) {
  if (s.key == "frame_cap") {
    const int fps = BlurFrameCapNow();
    return fps <= 0 ? "Off" : std::to_string(fps);
  }
  return rex::cvar::GetFlagByName(s.key);
}

const ImGuiKey kGamepadKeys[] = {
    ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceRight, ImGuiKey_GamepadFaceUp,   ImGuiKey_GamepadFaceLeft,
    ImGuiKey_GamepadDpadUp,   ImGuiKey_GamepadDpadDown,  ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight,
    ImGuiKey_GamepadL1,       ImGuiKey_GamepadR1,        ImGuiKey_GamepadL2,       ImGuiKey_GamepadR2,
    ImGuiKey_GamepadStart,    ImGuiKey_GamepadBack,      ImGuiKey_GamepadL3,       ImGuiKey_GamepadR3,
    ImGuiKey_Escape,          ImGuiKey_F8,               ImGuiKey_Enter,
};

bool Pressed(ImGuiKey a, ImGuiKey b = ImGuiKey_None, ImGuiKey c = ImGuiKey_None, bool repeat = true) {
  return ImGui::IsKeyPressed(a, repeat) || (b != ImGuiKey_None && ImGui::IsKeyPressed(b, repeat)) ||
         (c != ImGuiKey_None && ImGui::IsKeyPressed(c, repeat));
}

// The tabs' names in the menu's language (DrawTabs).
std::string TabName(int i) {
  if (i == 0) return Tr(T_TAB_SETTINGS);
  if (i == 1) return Tr(T_TAB_ACHIEVEMENTS);
  if (i == 2) return Tr(T_TAB_CONTROLS_SINGLE);
  return Tr(T_TAB_CREDITS);
}

}  // namespace

const char* GameMenuText(int id) { return Tr(id); }  // banjo-nx (2026-11-19): game_menu.h
std::vector<GameMenuDialog::Setting> GameMenuSettingsRows(int language_row, const std::string& file) {
  const int saved = g_lang;
  g_lang = language_row >= 0 && language_row < kMenuLanguages ? language_row : 0;
  std::vector<GameMenuDialog::Setting> rows = MakeSettings(file);
  g_lang = saved;
  return rows;
}
std::string GameMenuCurrentRaw(const GameMenuDialog::Setting& s) { return CurrentRaw(s); }

// ---- Fonts ----------------------------------------------------------------------------------------------------------

void AddGameMenuFonts(ImFontAtlas* atlas) {
  if (!atlas)
    return;
  // blur-nx (2026-11-18, the user: "add a couple font options as well for the UI including the debug pixelly font but
  // keep the current as default"): menu_font, baked at start (the Switch's drawer has a fixed atlas). The others are
  // Dear ImGui's own (misc/fonts: game_menu_fonts.h, made by CMake), kept in the NRO.
  // The glyphs: Latin (with Latin Extended-A), Cyrillic, punctuation and the CJK forms the texts use; every character
  // of the menu's texts in its language at start (the language key, "System" the console's) and the languages' own
  // names; Japanese and Chinese: their common characters too (the game's achievements in them).
  static ImVector<ImWchar> s_ranges;
  {
    static const ImWchar kBase[] = {0x0020, 0x017F, 0x0400, 0x045F, 0x2010, 0x2027, 0x2190, 0x2193, 0x25B2, 0x25C0,
                                    0x3000, 0x303F, 0xFF01, 0xFF5E, 0};
    ImFontGlyphRangesBuilder builder;
    builder.AddRanges(kBase);
    const int lang = RowOfXLanguage(rex::system::EffectiveLanguage());
    for (int i = 0; i < kMenuTextCount; ++i)
      if (kMenuTextTable[lang][i])
        builder.AddText(kMenuTextTable[lang][i]);
    for (const char* n : kMenuLanguageNames)
      builder.AddText(n);
    if (lang == 8)
      builder.AddRanges(atlas->GetGlyphRangesJapanese());
    if (lang == 10 || lang == 11)
      builder.AddRanges(atlas->GetGlyphRangesChineseSimplifiedCommon());
    s_ranges.clear();
    builder.BuildRanges(&s_ranges);
    g_cjk_sizes_once = lang >= 8;
  }
  const ImWchar* kRanges = s_ranges.Data;
  const std::string& name = REXCVAR_GET(menu_font);
  auto is = [&](const char* n) { return rex::string::compare_case(name.c_str(), n) == 0; };
  ImFontConfig config;
  config.FontDataOwnedByAtlas = false;  // static data, or the system's shared memory
  config.OversampleH = 2;
  config.OversampleV = 1;
  const void* data = nullptr;
  int size = 0;
  float sizes[4] = {22.0f, 33.0f, 18.0f, 27.0f};  // the rows' and the smaller text's, for 720 and 1080 lines
  if (is("Pixel")) {
    // ProggyTiny (10 px) at 2x and 3x, whole pixels (the debug overlay's font).
    data = kMenuFontProggyTiny;
    size = int(sizeof(kMenuFontProggyTiny));
    config.OversampleH = 1;
    config.PixelSnapH = true;
    sizes[0] = 20.0f, sizes[1] = 30.0f, sizes[2] = 20.0f, sizes[3] = 30.0f;
  } else if (is("Roboto")) {
    data = kMenuFontRoboto, size = int(sizeof(kMenuFontRoboto));
  } else if (is("Karla")) {
    data = kMenuFontKarla, size = int(sizeof(kMenuFontKarla));
  } else if (is("Cousine")) {
    data = kMenuFontCousine, size = int(sizeof(kMenuFontCousine));
    sizes[0] = 20.0f, sizes[1] = 30.0f, sizes[2] = 17.0f, sizes[3] = 25.0f;
  }
#if REX_PLATFORM_SWITCH
  plInitialize(0 /* PlServiceType_User */);  // for the shared fonts (System, and the merged ones)
  if (!data) {  // System (the default): the console's shared font
    BlurPlFontData font{};
    if (plGetSharedFontByType(&font, 0 /* PlSharedFontType_Standard */) == 0 && font.address && font.size) {
      data = font.address;
      size = int(font.size);
    }
  }
#endif
  if (!data) {  // no system font (the PC): Roboto
    data = kMenuFontRoboto;
    size = int(sizeof(kMenuFontRoboto));
  }
  void* bytes = const_cast<void*>(data);
  g_size_main[0] = sizes[0], g_size_main[1] = sizes[1], g_size_text[0] = sizes[2], g_size_text[1] = sizes[3];
  // The console's fonts merged in for the glyphs the chosen one lacks (Cyrillic, CJK, the languages' own names): the
  // standard (Latin, Cyrillic, Japanese), Korean, and the two Chinese ones.
  auto add = [&](float px) {
    ImFont* f = atlas->AddFontFromMemoryTTF(bytes, size, px, &config, kRanges);
#if REX_PLATFORM_SWITCH
    for (int type : {0 /* Standard */, 4 /* KO */, 1 /* ChineseSimplified */, 3 /* ChineseTraditional */}) {
      BlurPlFontData shared{};
      if (plGetSharedFontByType(&shared, type) != 0 || !shared.address || !shared.size || shared.address == data)
        continue;
      ImFontConfig merge = config;
      merge.MergeMode = true;
      merge.FontDataOwnedByAtlas = false;
      merge.PixelSnapH = false;
      merge.OversampleH = 2;
      atlas->AddFontFromMemoryTTF(shared.address, int(shared.size), px, &merge, kRanges);
    }
#endif
    return f;
  };
  // Japanese and Chinese (thousands of characters) at the 720-line sizes only; a 1080-line display scales them.
  g_font_small = add(sizes[0]);
  g_font_small_text = add(sizes[2]);
  g_font_large = g_cjk_sizes_once ? g_font_small : add(sizes[1]);
  g_font_large_text = g_cjk_sizes_once ? g_font_small_text : add(sizes[3]);
}

// ---- The dialog -----------------------------------------------------------------------------------------------------

GameMenuDialog::GameMenuDialog(rex::ui::ImGuiDrawer* drawer, std::filesystem::path config_path,
                               std::function<rex::Runtime*()> runtime,
                               std::function<rex::ui::ImmediateDrawer*()> immediate_drawer,
                               std::function<void()> on_exit)
    : rex::ui::ImGuiDialog(drawer),
      config_path_(std::move(config_path)),
      runtime_(std::move(runtime)),
      immediate_drawer_(std::move(immediate_drawer)),
      on_exit_(std::move(on_exit)) {
  rex::ui::RegisterBind("bind_game_menu", "F8", "Open or close the game menu (A+B+X+Y+L+R on the Switch)",
                        [this] { Toggle(); });
}

GameMenuDialog::~GameMenuDialog() {
  rex::ui::UnregisterBind("bind_game_menu");
  if (state_ != State::kClosed)
    rex::ui::SetGameInputBlocked(false);
}

void GameMenuDialog::Toggle() {
  if (state_ == State::kClosed)
    Open();
  else if (state_ == State::kOpening || state_ == State::kOpen)
    BeginClose();
}

void GameMenuDialog::Open() {
  // The menu's language: the game's (the language key's choice, "System" the console's), as the game shows it: its own
  // data's language for that one (English when the game lacks it). The rows take it at their first open, and again
  // when it differs (the game's data may load after a first open).
  const int lang = UiLanguage();
  if (!loaded_ || lang != g_lang) {
    g_lang = lang;
    if (loaded_)
      Relabel();
  }
  LoadValues();
  rex::ui::SetGameInputBlocked(true);
  exit_armed_ = false;
  state_ = State::kOpening;
  scroll_to_row_ = true;
  draws_since_open_ = 0;  // port 436
  REXLOG_INFO("game menu: open");
}

void GameMenuDialog::BeginClose() {
  exit_armed_ = false;
  // The heavy live settings (the resolutions, MSAA) take their last choice now, once.
  for (Setting& s : settings_)
    if (s.apply_on_close && s.dirty)
      Apply(s);
  Save();
  state_ = State::kClosing;
  REXLOG_INFO("game menu: closed");
}

void GameMenuDialog::TriggerCleanExit() {
  exit_armed_ = false;
  Save();
  REXLOG_INFO("game menu: clean exit requested");
  rex::ui::SetGameInputBlocked(false);
  state_ = State::kClosed;
  if (on_exit_)
    on_exit_();
}

int GameMenuDialog::UiLanguage() const {
  uint32_t lang = rex::system::EffectiveLanguage();
  rex::Runtime* runtime = runtime_ ? runtime_() : nullptr;
  if (runtime && runtime->kernel_state()) {
    const auto db = runtime->kernel_state()->title_xdbf();
    if (db.is_valid())
      lang = uint32_t(db.GetExistingLanguage(static_cast<rex::system::XLanguage>(lang)));
  }
  return RowOfXLanguage(lang);
}

void GameMenuDialog::Relabel() {
  auto copy = [](std::vector<Setting>& to, const std::vector<Setting>& from) {
    for (size_t i = 0; i < to.size() && i < from.size(); ++i) {
      to[i].label = from[i].label;
      to[i].help = from[i].help;
      for (size_t j = 0; j < to[i].choices.size() && j < from[i].choices.size(); ++j)
        to[i].choices[j].label = from[i].choices[j].label;
    }
  };
  const std::string file = config_path_.filename().string();
  copy(settings_, MakeSettings(file));
  copy(controls_, MakeControls(file));
}

void GameMenuDialog::LoadValues() {
  if (!loaded_) {
    const std::string file = config_path_.filename().string();
    settings_ = MakeSettings(file);
    controls_ = MakeControls(file);
  }
  auto load = [&](Setting& s) {
    if (s.key == kResetKey || s.key == kExitKey)
      return;
    // A * setting keeps what was chosen for the next start; the others show what the game runs with now.
    if (loaded_ && (s.restart || s.dirty))
      return;
    const std::string raw = CurrentRaw(s);
    s.value = FindChoice(s, raw);
    if (s.value < 0)
      s.custom = raw;
    if (!loaded_)
      s.running = s.value;
  };
  for (Setting& s : settings_)
    load(s);
  for (Setting& s : controls_)
    load(s);
  loaded_ = true;
}

void GameMenuDialog::Change(Setting& s, int step) {
  if (s.key == kExitKey) {
    if (!exit_armed_) {
      exit_armed_ = true;
    } else {
      TriggerCleanExit();
    }
    return;
  }
  exit_armed_ = false;
  if (s.key == kResetKey) {
    for (Setting& b : controls_)
      if (b.key.rfind("input_p1_", 0) == 0 && b.value != b.default_choice) {
        b.value = b.default_choice;
        b.dirty = true;
        Apply(b);
      }
    return;
  }
  const int n = int(s.choices.size());
  if (n == 0)
    return;
  s.value = s.value < 0 ? (step > 0 ? 0 : n - 1) : (s.value + step % n + n) % n;
  s.dirty = true;
  if (!s.apply_on_close)
    Apply(s);
}

void GameMenuDialog::Apply(Setting& s) {
  if (s.restart || s.value < 0)
    return;  // read at start: written for the next one
  const Choice& c = s.choices[size_t(s.value)];
  if (s.key == "frame_cap") {
    BlurSetFrameCapLive(c.raw == "Off" ? 0 : std::atoi(c.raw.c_str()));
    return;
  }
  if (s.key == "menu_font") {  // the atlas made again before the next frame, with this font
    rex::cvar::SetFlagByName(s.key, c.raw);
    imgui_drawer()->RequestFontRebuild();
    return;
  }
  if (s.key == "input_menu_combo") {  // the driver's own copy (the key's string is read at start only), and the key
    rex::cvar::SetFlagByName(s.key, c.raw);  // (the row reads it back at the next opening: the first test showed the old)
#if REX_PLATFORM_SWITCH
    rex::input::nx::SetGameMenuCombo(c.raw);
#endif
    return;
  }
  if (!rex::cvar::SetFlagByName(s.key, c.raw))
    REXLOG_WARN("game menu: {} = {} not taken", s.key, c.raw);
#if REX_PLATFORM_SWITCH
  if (s.key.rfind("input_p", 0) == 0)
    rex::input::nx::RebuildButtonMaps();
#endif
}

void GameMenuDialog::Save() {
  std::vector<FileEdit> edits;
  auto collect = [&](Setting& s) {
    if (!s.dirty || s.key == kResetKey || s.key == kExitKey || s.value < 0)
      return;
    s.dirty = false;
    FileEdit e;
    e.key = s.key;
    if (!s.always_in_file && s.value == s.default_choice)
      e.remove = true;
    else
      e.toml = s.choices[size_t(s.value)].toml;
    edits.push_back(std::move(e));
  };
  for (Setting& s : settings_)
    collect(s);
  for (Setting& s : controls_)
    collect(s);
  if (edits.empty())
    return;
  const bool ok = UpdateConfigFile(config_path_, edits);
  REXLOG_INFO("game menu: {} setting(s) written to {}{}", edits.size(), config_path_.string(), ok ? "" : ": FAILED");
#if REX_PLATFORM_SWITCH
  // The four-core option's file at once (the forwarder's NPDM), so the next start has the cores it says.
  for (const FileEdit& e : edits)
    if (e.key == "four_core_mode")
      REXLOG_INFO("game menu: four-core mode {}: {}", e.toml, RexSwitchApplyFourCoreMode(e.toml == "true" ? 1 : 0));
#endif
}

rex::system::AchievementManager* GameMenuDialog::Achievements() const {
  rex::Runtime* runtime = runtime_ ? runtime_() : nullptr;
  return runtime && runtime->kernel_state() ? &runtime->kernel_state()->achievements() : nullptr;
}

bool GameMenuDialog::AnyButtonDown() const {
  for (ImGuiKey k : kGamepadKeys)
    if (ImGui::IsKeyDown(k))
      return true;
  return false;
}

int GameMenuDialog::RowCount() const {
  if (tab_ == kSettings)
    return int(settings_.size());
  if (tab_ == kAchievements) {
    rex::system::AchievementManager* manager = Achievements();
    return manager ? int(manager->ListAchievements().size()) : 0;
  }
  if (tab_ == kControls)
    return int(controls_.size());
  return CreditsSelectableCount();
}

void GameMenuDialog::OnDraw(ImGuiIO& io) {
  if (state_ == State::kClosed)
    return;
  // Port 436 (2026-11-30; Theft4-NX's U21): proof in the log that the menu is drawn and presented, not only open (its
  // first frame and its 120th), with the overlay's counts.
  if (++draws_since_open_ == 1 || draws_since_open_ == 120) {
#if BANJO_RENUT_RENDERER
    const std::string overlay = renut::gpu::OverlayDiag();
#else
    const std::string overlay = "not Renut's renderer";
#endif
    REXLOG_INFO("game menu: frame {} drawn ({:.0f}x{:.0f}); the overlay so far: {}", draws_since_open_, io.DisplaySize.x,
                io.DisplaySize.y, overlay);
  }
  if (state_ == State::kClosing) {
    // Nothing drawn; the game gets its controllers back once every button is up (the + that closed the menu too).
    if (!AnyButtonDown()) {
      rex::ui::SetGameInputBlocked(false);
      state_ = State::kClosed;
    }
    return;
  }
  if (state_ == State::kOpening && !AnyButtonDown())
    state_ = State::kOpen;  // the six buttons that opened it are up: from now on the presses are the menu's

  ImFont* font = MenuFont(io);
  if (font)
    ImGui::PushFont(font, MenuFontSize(io));
  const float scale = font ? 1.0f : std::max(1.0f, io.DisplaySize.y / 720.0f) * 1.55f;

  // ---- Input (the menu's own: the window takes no ImGui navigation) ----
  const int before_tab = tab_;
  if (state_ == State::kOpen) {
    if (Pressed(ImGuiKey_GamepadStart, ImGuiKey_Escape, ImGuiKey_None, false)) {
      if (font)
        ImGui::PopFont();
      BeginClose();
      return;
    }
    if (Pressed(ImGuiKey_GamepadL1, ImGuiKey_PageUp, ImGuiKey_None, false)) {
      tab_ = (tab_ + kTabCount - 1) % kTabCount;
      exit_armed_ = false;
    }
    if (Pressed(ImGuiKey_GamepadR1, ImGuiKey_PageDown, ImGuiKey_None, false)) {
      tab_ = (tab_ + 1) % kTabCount;
      exit_armed_ = false;
    }
    const int rows = RowCount();
    int& row = row_[tab_];
    if (rows > 0) {
      if (Pressed(ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadLStickUp, ImGuiKey_UpArrow)) {
        row = tab_ == kCredits ? std::max(0, row - 1) : (row + rows - 1) % rows;
        exit_armed_ = false;
        scroll_to_row_ = true;
      }
      if (Pressed(ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadLStickDown, ImGuiKey_DownArrow)) {
        row = tab_ == kCredits ? std::min(rows - 1, row + 1) : (row + 1) % rows;
        exit_armed_ = false;
        scroll_to_row_ = true;
      }
      row = std::clamp(row, 0, rows - 1);
      if (tab_ != kAchievements && tab_ != kCredits) {
        Setting& s = tab_ == kSettings ? settings_[size_t(row)] : controls_[size_t(row)];
        // Confirm by the layout, as ImGui's own (ApplyEntry): the bottom button with the Xbox layout, else A.
        const ImGuiKey confirm = io.ConfigNavSwapGamepadButtons ? ImGuiKey_GamepadFaceRight : ImGuiKey_GamepadFaceDown;
        if (s.key == kExitKey) {
          if (Pressed(confirm, ImGuiKey_Enter, ImGuiKey_None, false))
            Change(s, +1);
        } else {
          if (Pressed(ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadLStickLeft, ImGuiKey_LeftArrow))
            Change(s, -1);
          if (Pressed(ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadLStickRight, ImGuiKey_RightArrow) ||
              Pressed(confirm, ImGuiKey_Enter, ImGuiKey_None, false))
            Change(s, +1);
        }
      }
    }
  }
  if (state_ == State::kClosed) {
    if (font)
      ImGui::PopFont();
    return;
  }
  if (tab_ != before_tab)
    scroll_to_row_ = true;

  // ---- The window ----
  // Sized to its contents (the user: "get rid of some white space at the bottom"): the tabs, the list in whole rows, the
  // footer; centred. The same height on every tab.
  SetTheme(REXCVAR_GET(menu_color), ImGui::GetTime());
  const float font_px = font ? MenuFontSize(io) : ImGui::GetFontSize() * scale;
  row_height_ = font_px * 1.75f;
  PickTextFont(io);
  const ImVec2 pad(22.0f, 12.0f);
  const float win_w = std::floor(io.DisplaySize.x * 0.88f);
  const float tabs_h = font_px * 2.4f + 6.0f;  // DrawTabs: the bar, the line under it, a gap
  const float footer = FooterHeight(win_w - 2.0f * pad.x);
  const float room = io.DisplaySize.y * 0.92f - 2.0f * pad.y - tabs_h - footer;
  const float list = std::max(row_height_, std::floor(room / row_height_) * row_height_);
  const float win_h = 2.0f * pad.y + tabs_h + list + footer + 2.0f;
  ImGui::SetNextWindowPos(ImVec2(std::floor((io.DisplaySize.x - win_w) * 0.5f), std::floor((io.DisplaySize.y - win_h) * 0.5f)),
                          ImGuiCond_Always);
  ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_Always);
  ImGui::SetNextWindowFocus();
  ImGui::PushStyleColor(ImGuiCol_WindowBg, BackgroundBlack());  // port 180: menu_background_opacity
  ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_Border, kAccent);
  ImGui::PushStyleColor(ImGuiCol_Text, kText);
  ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, kPanel);
  ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, kAccentDim);
  ImGui::PushStyleColor(ImGuiCol_PlotHistogram, kAccent);
  ImGui::PushStyleColor(ImGuiCol_FrameBg, kAccentDark);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, pad);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
  const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                                 ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar |
                                 ImGuiWindowFlags_NoScrollWithMouse;
  if (ImGui::Begin("##blur_game_menu", nullptr, flags)) {
    if (!font)
      ImGui::SetWindowFontScale(scale);
    const float width = ImGui::GetContentRegionAvail().x;
    DrawTabs(width);
    // The Achievements and Credits tabs have no per-row help: their content uses the footer's help space.
    const float footer_here = (tab_ == kAchievements || tab_ == kCredits) ? FooterKeysHeight() : footer;
    ImGui::BeginChild("##list", ImVec2(0.0f, list + footer - footer_here), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar);
    if (!font)
      ImGui::SetWindowFontScale(scale);
    if (tab_ == kSettings)
      DrawSettingsRows(settings_, false);
    else if (tab_ == kAchievements)
      DrawAchievements();
    else if (tab_ == kControls)
      DrawSettingsRows(controls_, true);
    else
      DrawCredits();
    ImGui::EndChild();
    DrawFooter(footer_here);
  }
  ImGui::End();
  ImGui::PopStyleVar(4);
  ImGui::PopStyleColor(8);
  if (font)
    ImGui::PopFont();
}

void GameMenuDialog::DrawTabs(float width) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float font = ImGui::GetFontSize();
  const float height = font * 1.9f;
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  // L and R at the ends, the tabs between them, as the mockup: names split by bars. The names in the rows' font when
  // they fit between L and R, else in the smaller text's (the console's first test: P3 and P4 ran off the right).
  const float hint_w = font * 1.6f;
  auto hint = [&](float x, const char* t) {
    const ImVec2 a(x, origin.y + height * 0.14f), b(x + hint_w, origin.y + height * 0.86f);
    dl->AddRect(a, b, U32(kAccentDim), 5.0f, 0, 2.0f);
    const ImVec2 ts = ImGui::CalcTextSize(t);
    dl->AddText(ImVec2(a.x + (hint_w - ts.x) * 0.5f, origin.y + (height - ts.y) * 0.5f), U32(kTextDim), t);
  };
  hint(origin.x, "L");
  hint(origin.x + width - hint_w, "R");
  const float room = width - 2.0f * (hint_w + font * 0.6f);
  ImFont* tab_font = ImGui::GetFont();
  float tab_size = font;
  float sep = font * 1.1f, pad = font * 0.45f;
  auto total_of = [&](ImFont* f, float size, float s) {
    float total = 0.0f;
    for (int i = 0; i < kTabCount; ++i)
      total += f->CalcTextSizeA(size, FLT_MAX, 0.0f, TabName(i).c_str()).x + (i ? s : 0.0f);
    return total;
  };
  if (total_of(tab_font, tab_size, sep) > room) {
    tab_font = g_text_font;
    tab_size = g_text_size;
    sep = tab_size * 1.1f;
    pad = tab_size * 0.45f;
  }
  if (total_of(tab_font, tab_size, sep) > room) {
    sep = tab_size * 0.65f;
    pad = tab_size * 0.28f;
  }
  const float total = total_of(tab_font, tab_size, sep);
  float x = origin.x + hint_w + font * 0.6f + std::max(0.0f, (room - total) * 0.5f);
  for (int i = 0; i < kTabCount; ++i) {
    if (i) {
      const ImVec2 bar(x + sep * 0.5f, origin.y + height * 0.22f);
      dl->AddLine(bar, ImVec2(bar.x, origin.y + height * 0.78f), U32(kAccentDim), 2.0f);
      x += sep;
    }
    const std::string name = TabName(i);
    const ImVec2 ts = tab_font->CalcTextSizeA(tab_size, FLT_MAX, 0.0f, name.c_str());
    const ImVec2 a(x - pad, origin.y + height * 0.1f), b(x + ts.x + pad, origin.y + height * 0.9f);
    ImGui::SetCursorScreenPos(a);
    ImGui::PushID(i);
    ImGui::InvisibleButton("##tab", ImVec2(b.x - a.x, b.y - a.y));
    if (ImGui::IsItemClicked() && state_ == State::kOpen && tab_ != i) {
      tab_ = i;
      exit_armed_ = false;
      scroll_to_row_ = true;
    }
    ImGui::PopID();
    if (i == tab_)
      dl->AddRectFilled(a, b, U32(kAccent), 6.0f);
    dl->AddText(tab_font, tab_size, ImVec2(x, origin.y + (height - ts.y) * 0.5f),
                i == tab_ ? U32(kBlack, 1.0f / kBlack.w) : U32(kText), name.c_str());
    x += ts.x;
  }
  // The thick line under the tabs (with Rainbow, the hues along it, turning).
  if (g_rainbow) {
    constexpr int kParts = 12;
    const float x0 = origin.x - 4.0f, w = width + 8.0f;
    for (int i = 0; i < kParts; ++i) {
      const ImU32 c0 = U32(Hue(g_rainbow_hue + float(i) / kParts)), c1 = U32(Hue(g_rainbow_hue + float(i + 1) / kParts));
      dl->AddRectFilledMultiColor(ImVec2(x0 + w * i / kParts, origin.y + height + 2.0f),
                                  ImVec2(x0 + w * (i + 1) / kParts, origin.y + height + 6.0f), c0, c1, c1, c0);
    }
  } else {
    dl->AddRectFilled(ImVec2(origin.x - 4.0f, origin.y + height + 2.0f),
                      ImVec2(origin.x + width + 4.0f, origin.y + height + 6.0f), U32(kAccent));
  }
  ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + height + 6.0f + font * 0.5f));
  ImGui::Dummy(ImVec2(width, 0.0f));
}

void GameMenuDialog::DrawSettingsRows(std::vector<Setting>& rows, bool controls) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float width = ImGui::GetContentRegionAvail().x;
  const float font = ImGui::GetFontSize();
  const float pad = font * 0.7f;
  const float value_x = width * 0.52f;
  const float value_w = width - value_x - pad;
  const float arrow_w = font * 1.6f;
  const bool by_position = rex::cvar::GetFlagByName("input_xbox_layout") == "true";
  int& selected = row_[tab_];
  for (size_t i = 0; i < rows.size(); ++i) {
    Setting& s = rows[i];
    const bool sel = int(i) == selected;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(int(i));
    ImGui::InvisibleButton("##row", ImVec2(width, row_height_));
    if (ImGui::IsItemClicked() && state_ == State::kOpen) {
      const float mx = ImGui::GetIO().MousePos.x - p.x;
      if (s.key == kExitKey) {
        Change(s, +1);
      } else if (s.key != kResetKey && mx >= value_x && mx < value_x + arrow_w) {
        Change(s, -1);
      } else if (mx >= value_x + value_w - arrow_w || (sel && mx >= value_x) || s.key == kResetKey) {
        Change(s, +1);
      } else {
        exit_armed_ = false;
      }
      selected = int(i);
    }
    if (sel && scroll_to_row_) {
      // Whole rows: the chosen one in the middle where the list allows.
      const int visible = std::max(1, int(ImGui::GetWindowHeight() / row_height_ + 0.01f));
      const int first = std::clamp(int(i) - visible / 2, 0, std::max(0, int(rows.size()) - visible));
      ImGui::SetScrollY(float(first) * row_height_);
      scroll_to_row_ = false;
    }
    ImGui::PopID();
    // The row: a band and a bar for the chosen one, a thin line under the others.
    const ImVec2 a(p.x, p.y + 2.0f), b(p.x + width, p.y + row_height_ - 2.0f);
    if (sel) {
      dl->AddRectFilled(a, b, U32(kAccentDark), 6.0f);
      dl->AddRectFilled(a, ImVec2(a.x + 5.0f, b.y), U32(kAccent), 2.0f);
    } else {
      dl->AddLine(ImVec2(a.x + pad, b.y + 1.0f), ImVec2(b.x - pad, b.y + 1.0f), U32(kAccentDim, 0.35f), 1.0f);
    }
    const float ty = p.y + (row_height_ - font) * 0.5f;
    std::string label = s.label;
    dl->AddText(ImVec2(p.x + pad * 1.6f, ty), U32(sel ? kText : kTextDim), label.c_str());
    if (s.restart) {
      const float lw = ImGui::CalcTextSize(label.c_str()).x;
      dl->AddText(ImVec2(p.x + pad * 1.6f + lw + font * 0.15f, ty), U32(kAccent), "*");
    }
    // The value, between its arrows.
    std::string value;
    const bool is_action = (s.key == kResetKey || s.key == kExitKey);
    if (s.key == kExitKey) {
      value = Tr(exit_armed_ ? R_EXIT_CONFIRM : R_EXIT_PRESS);
    } else if (s.key == kResetKey) {
      value = s.choices[0].label;
    } else if (s.value < 0) {
      value = s.custom;
    } else if (controls && s.value == 0) {
      if (const XboxButton* xb = FindXboxButtonByKey(s.key)) {
        // "Default (B)": the Switch button the layout gives this Xbox button.
        value = TrS(C_DEFAULT_OF, ButtonName(by_position ? xb->by_position : xb->by_letter).c_str());
      } else {
        value = s.choices[size_t(s.value)].label;
      }
    } else {
      value = s.choices[size_t(s.value)].label;
    }
    const bool pending = s.restart && s.value != s.running;
    const bool warn = (s.key == "four_core_mode" && s.value != s.default_choice) ||
                      (s.key == kExitKey && exit_armed_);  // Off or armed exit: warning colour
    const ImVec2 vs = ImGui::CalcTextSize(value.c_str());
    const float vx = p.x + value_x + (value_w - vs.x) * 0.5f;
    dl->AddText(ImVec2(vx, ty), U32(warn ? kWarn : pending ? kPending : (sel ? kAccent : kText)), value.c_str());
    if (sel && !is_action) {
      const float cy = p.y + row_height_ * 0.5f, h = font * 0.32f;
      const float lx = p.x + value_x + arrow_w * 0.35f, rx = p.x + value_x + value_w - arrow_w * 0.35f;
      dl->AddTriangleFilled(ImVec2(lx, cy), ImVec2(lx + h * 1.3f, cy - h), ImVec2(lx + h * 1.3f, cy + h), U32(kAccent));
      dl->AddTriangleFilled(ImVec2(rx, cy), ImVec2(rx - h * 1.3f, cy - h), ImVec2(rx - h * 1.3f, cy + h), U32(kAccent));
    }
    if (pending) {
      const char* tag = Tr(F_NEXT);
      const ImVec2 tsz = TextSize(tag);
      const float tx = std::min(vx + vs.x + font * 0.6f, p.x + width - tsz.x - pad);
      dl->AddText(g_text_font, g_text_size, ImVec2(tx, ty + (font - g_text_size) * 0.7f), U32(kPending, 0.85f), tag);
    }
  }
}

void GameMenuDialog::DrawAchievements() {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float width = ImGui::GetContentRegionAvail().x;
  const float font = ImGui::GetFontSize();
  const float pad = font * 0.7f;
  rex::system::AchievementManager* manager = Achievements();
  if (!manager) {
    ImGui::TextColored(kTextDim, "%s", Tr(A_NOT_LOADED));
    return;
  }
  if (!icons_) {
    rex::ui::ImmediateDrawer* immediate = immediate_drawer_ ? immediate_drawer_() : nullptr;
    rex::Runtime* runtime = runtime_ ? runtime_() : nullptr;
    if (immediate && runtime)
      icons_ = std::make_unique<rex::ui::AchievementIconCache>(immediate, runtime);
  }
  const auto list = manager->ListAchievements();
  int unlocked = 0, earned = 0, total = 0;
  for (const auto& a : list) {
    total += int(a.gamerscore);
    if (manager->IsUnlocked(a.id)) {
      ++unlocked;
      earned += int(a.gamerscore);
    }
  }
  if (list.empty()) {
    ImGui::TextColored(kTextDim, "%s", Tr(A_NONE));
    return;
  }
  // The summary and its bar.
  {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    char line[96];
    std::snprintf(line, sizeof(line), "%s", TrDD(A_UNLOCKED_OF, unlocked, int(list.size())).c_str());
    dl->AddText(ImVec2(p.x + pad, p.y), U32(kText), line);
    std::snprintf(line, sizeof(line), "%dG / %dG", earned, total);
    const float gw = ImGui::CalcTextSize(line).x;
    dl->AddText(ImVec2(p.x + width - pad - gw, p.y), U32(kAccent), line);
    const float by = p.y + font * 1.35f, bh = font * 0.32f;
    dl->AddRectFilled(ImVec2(p.x + pad, by), ImVec2(p.x + width - pad, by + bh), U32(kAccentDark), bh * 0.5f);
    const float frac = float(unlocked) / float(list.size());
    if (frac > 0.0f)
      dl->AddRectFilled(ImVec2(p.x + pad, by), ImVec2(p.x + pad + (width - 2.0f * pad) * frac, by + bh), U32(kAccent),
                        bh * 0.5f);
    ImGui::Dummy(ImVec2(width, font * 2.1f));
  }
  const float row_h = font * 2.9f;
  const float icon = row_h - font * 0.6f;
  int& selected = row_[tab_];
  ImGui::BeginChild("##ach", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar);
  ImDrawList* cl = ImGui::GetWindowDrawList();
  const float cw = ImGui::GetContentRegionAvail().x;
  for (size_t i = 0; i < list.size(); ++i) {
    const auto& a = list[i];
    const bool got = manager->IsUnlocked(a.id);
    const bool sel = int(i) == selected;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(int(i));
    ImGui::InvisibleButton("##a", ImVec2(cw, row_h));
    if (ImGui::IsItemClicked() && state_ == State::kOpen)
      selected = int(i);
    if (sel && scroll_to_row_) {
      const int visible = std::max(1, int(ImGui::GetWindowHeight() / row_h + 0.01f));
      const int first = std::clamp(int(i) - visible / 2, 0, std::max(0, int(list.size()) - visible));
      ImGui::SetScrollY(float(first) * row_h);
      scroll_to_row_ = false;
    }
    ImGui::PopID();
    const ImVec2 ra(p.x, p.y + 2.0f), rb(p.x + cw, p.y + row_h - 2.0f);
    if (sel) {
      cl->AddRectFilled(ra, rb, U32(kAccentDark), 6.0f);
      cl->AddRectFilled(ra, ImVec2(ra.x + 5.0f, rb.y), U32(kAccent), 2.0f);
    } else if (got) {
      cl->AddRectFilled(ra, rb, U32(kPanel), 6.0f);
    }
    // The game's own image (its default.xex's), dimmed while locked.
    const ImVec2 ia(p.x + pad * 1.4f, p.y + (row_h - icon) * 0.5f), ib(ia.x + icon, ia.y + icon);
    rex::ui::ImmediateTexture* tex = icons_ ? icons_->GetIcon(a) : nullptr;
    if (tex)
      cl->AddImage(reinterpret_cast<ImTextureID>(tex), ia, ib, ImVec2(0, 0), ImVec2(1, 1),
                   got ? IM_COL32_WHITE : IM_COL32(90, 110, 95, 255));
    else
      cl->AddRect(ia, ib, U32(kAccentDim), 4.0f, 0, 2.0f);
    cl->AddRect(ia, ib, U32(got ? kAccent : kAccentDim), 4.0f, 0, got ? 2.0f : 1.0f);
    const float tx = ib.x + pad;
    const float text_w = p.x + cw - pad - tx;
    char score[16];
    std::snprintf(score, sizeof(score), "%uG", a.gamerscore);
    const float sw = ImGui::CalcTextSize(score).x;
    cl->AddText(ImVec2(p.x + cw - pad - sw, p.y + font * 0.35f), U32(got ? kAccent : kTextDim), score);
    cl->AddText(ImVec2(tx, p.y + font * 0.35f), U32(got ? kText : kTextDim), a.label.c_str());
    const std::string& desc = got ? a.description : a.unachieved_description;
    const char* tag = got ? Tr(A_UNLOCKED) : nullptr;
    const float tw = tag ? TextSize(tag).x + pad : 0.0f;
    cl->AddText(g_text_font, g_text_size, ImVec2(tx, p.y + font * 1.55f), U32(kTextDim, got ? 1.0f : 0.8f), desc.c_str(),
                nullptr, text_w - tw);
    if (tag)
      cl->AddText(g_text_font, g_text_size, ImVec2(p.x + cw - pad - TextSize(tag).x, p.y + font * 1.55f), U32(kAccent), tag);
  }
  ImGui::EndChild();
}

void GameMenuDialog::DrawCredits() {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float width = ImGui::GetContentRegionAvail().x;
  const float font = ImGui::GetFontSize();
  const float pad = font * 0.7f;

  // Lazy-decode the embedded 64x64 GitHub Mark icon once on first draw.
  if (!github_icon_tried_) {
    rex::ui::ImmediateDrawer* immediate = immediate_drawer_ ? immediate_drawer_() : nullptr;
    if (immediate) {
      github_icon_tried_ = true;
      int w = 0, h = 0;
      std::vector<uint8_t> rgba = rex::ui::DecodeImageRGBA(kMajinGitHubIconPng, sizeof(kMajinGitHubIconPng), w, h);
      if (!rgba.empty() && w > 0 && h > 0) {
        github_icon_ = immediate->CreateTexture(uint32_t(w), uint32_t(h), rex::ui::ImmediateTextureFilter::kLinear,
                                                false, rgba.data());
      }
    }
  }

  // Top GitHub repository banner: [GitHub Icon] kelvynzucco/majistic-nx
  {
    const float icon_sz = font * 2.15f;
    const float banner_h = std::max(icon_sz + pad * 1.1f, font + g_text_size * 2.35f + pad);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 ba(p.x, p.y + 2.0f), bb(p.x + width, p.y + banner_h);
    dl->AddRectFilled(ba, bb, U32(kPanel), 8.0f);
    dl->AddRect(ba, bb, U32(kAccentDim), 8.0f, 0, 1.5f);
    dl->AddRectFilled(ba, ImVec2(ba.x + 5.0f, bb.y), U32(kAccent), 2.0f);

    const ImVec2 ia(p.x + pad * 1.4f, p.y + 2.0f + (banner_h - 2.0f - icon_sz) * 0.5f);
    const ImVec2 ib(ia.x + icon_sz, ia.y + icon_sz);
    if (github_icon_) {
      dl->AddImage(reinterpret_cast<ImTextureID>(github_icon_.get()), ia, ib, ImVec2(0, 0), ImVec2(1, 1),
                   IM_COL32_WHITE);
    } else {
      dl->AddCircleFilled(ImVec2((ia.x + ib.x) * 0.5f, (ia.y + ib.y) * 0.5f), icon_sz * 0.45f, IM_COL32_WHITE, 24);
    }

    const float tx = ib.x + pad * 0.9f;
    const float text_block_h = font + g_text_size * 1.35f;
    const float ty = p.y + 2.0f + (banner_h - 2.0f - text_block_h) * 0.5f;
    dl->AddText(ImVec2(tx, ty), U32(kAccent), "kelvynzucco/majistic-nx");

    std::string subtitle = "Majin and the Forsaken Kingdom  |  Nintendo Switch (PAL 0.0.0.3)";
    const char* stamp = RexAppBuildStamp();
    if (stamp && stamp[0]) {
      subtitle += "  |  ";
      subtitle += stamp;
    }
    dl->AddText(g_text_font, g_text_size, ImVec2(tx, ty + font * 1.15f), U32(kTextDim), subtitle.c_str(), nullptr,
                p.x + width - pad - tx);
    ImGui::Dummy(ImVec2(width, banner_h + font * 0.45f));
  }

  // Scrollable credits list.
  int& selected = row_[tab_];
  ImGui::BeginChild("##credits", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_NoNav);
  ImDrawList* cl = ImGui::GetWindowDrawList();
  const float cw = ImGui::GetContentRegionAvail().x;
  const float text_w = std::max(120.0f, cw - pad * 2.6f);
  int item_idx = 0;

  for (size_t i = 0; i < std::size(kCreditsEntries); ++i) {
    const CreditEntry& e = kCreditsEntries[i];
    if (e.is_section) {
      const float sec_h = font * 1.45f;
      const ImVec2 p = ImGui::GetCursorScreenPos();
      const float sy = p.y + (i == 0 ? font * 0.1f : font * 0.35f);
      cl->AddText(ImVec2(p.x + pad * 0.8f, sy), U32(kAccent), e.title);
      const float lw = ImGui::CalcTextSize(e.title).x;
      const float line_y = sy + font * 0.55f;
      const float line_x = p.x + pad * 0.8f + lw + pad * 0.7f;
      if (line_x < p.x + cw - pad)
        cl->AddLine(ImVec2(line_x, line_y), ImVec2(p.x + cw - pad, line_y), U32(kAccentDim, 0.55f), 1.5f);
      ImGui::Dummy(ImVec2(cw, sec_h + (i == 0 ? 0.0f : font * 0.25f)));
      continue;
    }

    const int cur = item_idx++;
    const bool sel = cur == selected;
    const ImVec2 detail_sz = e.detail ? TextSize(e.detail, text_w) : ImVec2(0.0f, 0.0f);
    const float item_h = font * 1.25f + detail_sz.y + font * 0.55f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float item_top = ImGui::GetCursorPosY();

    ImGui::PushID(cur);
    ImGui::InvisibleButton("##cred", ImVec2(cw, item_h));
    if (ImGui::IsItemClicked() && state_ == State::kOpen)
      selected = cur;
    ImGui::PopID();

    if (sel && scroll_to_row_) {
      const float view_h = ImGui::GetWindowHeight();
      const float scroll_y = ImGui::GetScrollY();
      if (cur == 0) {
        ImGui::SetScrollY(0.0f);
      } else if (item_top < scroll_y + font * 1.5f) {
        ImGui::SetScrollY(std::max(0.0f, item_top - font * 1.5f));
      } else if (item_top + item_h > scroll_y + view_h - font * 0.5f) {
        ImGui::SetScrollY(std::max(0.0f, item_top + item_h - view_h + font * 0.5f));
      }
      scroll_to_row_ = false;
    }

    const ImVec2 ra(p.x, p.y + 2.0f), rb(p.x + cw - 4.0f, p.y + item_h - 2.0f);
    if (sel) {
      cl->AddRectFilled(ra, rb, U32(kAccentDark), 6.0f);
      cl->AddRectFilled(ra, ImVec2(ra.x + 4.0f, rb.y), U32(kAccent), 2.0f);
    } else {
      cl->AddLine(ImVec2(ra.x + pad, rb.y + 1.0f), ImVec2(rb.x - pad, rb.y + 1.0f), U32(kAccentDim, 0.28f), 1.0f);
    }
    cl->AddText(ImVec2(p.x + pad * 1.4f, p.y + font * 0.25f), U32(sel ? kAccent : kText), e.title);
    if (e.detail) {
      cl->AddText(g_text_font, g_text_size, ImVec2(p.x + pad * 1.4f, p.y + font * 1.35f),
                  U32(sel ? kText : kTextDim), e.detail, nullptr, text_w);
    }
  }
  ImGui::EndChild();
}

namespace {
// The footer's texts, in the menu's language.
#define kNote Tr(F_NOTE)
#define kKeysList Tr(F_KEYS)
#define kKeysScroll Tr(F_KEYS_SCROLL)
}  // namespace

// The chosen row's help (and whether it is the four-core warning).
static const std::string* HelpOf(int tab, const int* rows, const std::vector<GameMenuDialog::Setting>& settings,
                                 const std::vector<GameMenuDialog::Setting>& controls, bool* warning) {
  if (warning)
    *warning = false;
  if (tab == 0 && rows[0] < int(settings.size())) {
    if (warning)
      *warning = settings[size_t(rows[0])].key == "four_core_mode";
    return &settings[size_t(rows[0])].help;
  }
  if (tab == 2 && rows[2] < int(controls.size()))
    return &controls[size_t(rows[2])].help;
  return nullptr;
}

// The footer: the chosen row's help, then the * note (the Settings tab) and the buttons, on one line when they fit
// side by side, else on two. Its height is the same on every tab (the window's too): the tallest help of any row, and
// the note's line whether shown or not. Little padding (the user: "get rid of some white space at the bottom").
float GameMenuDialog::FooterHeight(float width) const {
  const float font = ImGui::GetFontSize();
  const float line = g_text_size * 1.3f;
  float help_h = line;
  auto taller = [&](const std::vector<Setting>& rows) {
    for (const Setting& s : rows)
      if (!s.help.empty())
        help_h = std::max(help_h, TextSize(s.help.c_str(), width - font * 0.6f).y + g_text_size * 0.3f);
  };
  taller(settings_);
  taller(controls_);
  const bool one_line = TextSize(kNote).x + TextSize(kKeysList).x + font * 1.5f <= width;
  return font * 0.55f + help_h + line * (one_line ? 1.0f : 2.0f);
}

float GameMenuDialog::FooterKeysHeight() const {
  return ImGui::GetFontSize() * 0.55f + g_text_size * 1.3f;
}

void GameMenuDialog::DrawFooter(float height) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float width = ImGui::GetContentRegionAvail().x;
  const float font = ImGui::GetFontSize();
  const float line = g_text_size * 1.3f;
  const ImVec2 p = ImGui::GetCursorScreenPos();
  dl->AddLine(ImVec2(p.x - 4.0f, p.y + font * 0.2f), ImVec2(p.x + width + 4.0f, p.y + font * 0.2f), U32(kAccentDim), 2.0f);
  bool warning = false;
  const std::string* help = HelpOf(tab_, row_, settings_, controls_, &warning);
  if (help && !help->empty())
    dl->AddText(g_text_font, g_text_size, ImVec2(p.x + font * 0.3f, p.y + font * 0.45f),
                U32(warning ? kWarn : kTextDim), help->c_str(), nullptr, width - font * 0.6f);
  // The * note and the buttons, at the bottom.
  const char* keys = (tab_ == kAchievements || tab_ == kCredits) ? kKeysScroll : kKeysList;
  const bool note = tab_ == kSettings;
  const bool one_line = TextSize(kNote).x + TextSize(kKeysList).x + font * 1.5f <= width;
  const float keys_y = p.y + height - line + (line - g_text_size) * 0.5f;
  dl->AddText(g_text_font, g_text_size, ImVec2(p.x + width - TextSize(keys).x - font * 0.3f, keys_y), U32(kTextDim),
              keys);
  if (note)
    dl->AddText(g_text_font, g_text_size, ImVec2(p.x + font * 0.3f, one_line ? keys_y : keys_y - line), U32(kAccent),
                kNote);
  ImGui::Dummy(ImVec2(width, height));
}

}  // namespace blur
