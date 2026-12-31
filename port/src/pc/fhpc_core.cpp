// Thornhollow PC layer: settings, environment, input, zip, saves, file dialogs, test hook.
#ifndef __ANDROID__
#include "fhpc.h"

#include <filesystem>
#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <mutex>
#include <set>

namespace fhpc {

std::string gUserDir = ".";
std::string gBaseDir;

int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
double now_sec() { return SDL_GetTicksNS() * 1e-9; }

// ---------------------------------------------------------------- files
bool file_exists(const std::string& path) {
  SDL_PathInfo info;
  return SDL_GetPathInfo(path.c_str(), &info) && info.type == SDL_PATHTYPE_FILE;
}
long long file_size(const std::string& path) {
  SDL_PathInfo info;
  if (!SDL_GetPathInfo(path.c_str(), &info) || info.type != SDL_PATHTYPE_FILE) return -1;
  return static_cast<long long>(info.size);
}
bool read_file(const std::string& path, std::vector<unsigned char>& out) {
  size_t size = 0;
  void* data = SDL_LoadFile(path.c_str(), &size);
  if (!data) return false;
  out.assign(static_cast<unsigned char*>(data), static_cast<unsigned char*>(data) + size);
  SDL_free(data);
  return true;
}
bool write_file_atomic(const std::string& path, const void* data, size_t size) {
  const std::string tmp = path + ".tmp";
  if (!SDL_SaveFile(tmp.c_str(), data, size)) return false;
  SDL_RemovePath(path.c_str());
  return SDL_RenamePath(tmp.c_str(), path.c_str());
}
void remove_tree(const std::string& path) {
  SDL_PathInfo info;
  if (!SDL_GetPathInfo(path.c_str(), &info)) return;
  if (info.type == SDL_PATHTYPE_DIRECTORY) {
    int count = 0;
    if (char** names = SDL_GlobDirectory(path.c_str(), nullptr, 0, &count)) {
      for (int i = 0; i < count; ++i) remove_tree(path + "/" + names[i]);
      SDL_free(names);
    }
  }
  SDL_RemovePath(path.c_str());
}

// ---------------------------------------------------------------- settings file
namespace {
std::map<std::string, std::string> sCfg;
bool sCfgLoaded = false;
std::string cfg_path() { return gUserDir + "/thornhollow.cfg"; }
void cfg_save();
void cfg_load() {
  if (sCfgLoaded) return;
  sCfgLoaded = true;
  // Settings from before the rename (Pocket-Hollow PC) carry over.
  SDL_PathInfo info;
  const std::string oldCfg = gUserDir + "/pocket-hollow.cfg";
  if (!SDL_GetPathInfo(cfg_path().c_str(), &info) && SDL_GetPathInfo(oldCfg.c_str(), &info))
    SDL_CopyFile(oldCfg.c_str(), cfg_path().c_str());
  std::ifstream in(cfg_path());
  std::string line;
  while (std::getline(in, line)) {
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
    const size_t eq = line.find('=');
    if (eq == std::string::npos || line.empty() || line[0] == '#') continue;
    sCfg[line.substr(0, eq)] = line.substr(eq + 1);
  }
  // The graphics card stopped answering last time. The one time it was caught in the act it was inside the upscaler,
  // so start without it rather than freeze again; it can be turned back on in Graphics.
  // DLAA is gone (the graphics card froze inside it): whoever had it on goes back to no upscaling.
  const auto was = sCfg.find("upscaler"), wasQ = sCfg.find("upscale_q");
  if (was != sCfg.end() && was->second == "1" && wasQ != sCfg.end() && wasQ->second == "0") {
    was->second = "0";
    wasQ->second = "1";
    sCfg["upscaler_froze"] = "2";
    cfg_save();
  }
  const auto up = sCfg.find("upscaler");
  if (up != sCfg.end() && up->second != "0" && SDL_GetPathInfo((gUserDir + "/gpu_hang.flag").c_str(), &info)) {
    up->second = "0";
    sCfg["upscaler_froze"] = "1";
    cfg_save();
  }
}
void cfg_save() {
  std::string out = "# Thornhollow settings (written by the launcher and the in-game menu)\n";
  for (const auto& [k, v] : sCfg) out += k + "=" + v + "\n";
  write_file_atomic(cfg_path(), out.data(), out.size());
}
} // namespace
int cfg(const std::string& key, int def) {
  cfg_load();
  const auto it = sCfg.find(key);
  return it == sCfg.end() ? def : std::atoi(it->second.c_str());
}
void cfg_set(const std::string& key, int value) {
  cfg_load();
  sCfg[key] = std::to_string(value);
  cfg_save();
}
std::string cfg_str(const std::string& key, const std::string& def) {
  cfg_load();
  const auto it = sCfg.find(key);
  return it == sCfg.end() ? def : it->second;
}
void cfg_set_str(const std::string& key, const std::string& value) {
  cfg_load();
  sCfg[key] = value;
  cfg_save();
}
void cfg_erase_prefix(const std::string& prefix) {
  cfg_load();
  for (auto it = sCfg.begin(); it != sCfg.end();) {
    if (it->first.compare(0, prefix.size(), prefix) == 0) it = sCfg.erase(it);
    else ++it;
  }
  cfg_save();
}

// ---------------------------------------------------------------- amethyst_live.cfg
bool extra_options() { return cfg("extra_options", 1) != 0; }
int am(int slot) { return cfg("am_" + std::to_string(slot), slot == 2 ? 1 : 0); }
void am_write() {
  static const int fov[] = {0, 10, 15, 20, 25, -16, -8};
  const bool extra = extra_options();
  std::string out;
  for (int k = 0; k < 42; ++k) {
    int v = extra ? am(k) : 0;  // Extra Options off: nothing from those tabs applies
    if (k == 4) v = fov[clampi(v, 0, 6)];
    else if (k == 15 || k == 19 || k == 20 || k == 24 || k == 25) v = 0;
    if (k) out += ' ';
    out += std::to_string(v);
  }
  write_file_atomic(gUserDir + "/amethyst_live.cfg", out.data(), out.size());
}
void am_set(int slot, int value) {
  cfg_set("am_" + std::to_string(slot), value);
  am_write();
}

// ---------------------------------------------------------------- mod_config.json / mods
namespace {
std::string modcfg_path() { return gUserDir + "/mod_config.json"; }
json json_file(const std::string& path) {
  std::ifstream in(path);
  if (!in) return json::object();
  json j = json::parse(in, nullptr, false);
  return j.is_object() ? j : json::object();
}
} // namespace
json modcfg_get(const char* mod, const char* key, const json& def) {
  const json j = json_file(modcfg_path());
  if (j.contains(mod) && j[mod].is_object() && j[mod].contains(key)) return j[mod][key];
  return def;
}
void modcfg_set(const char* mod, const char* key, const json& value) {
  json j = json_file(modcfg_path());
  if (!j[mod].is_object()) j[mod] = json::object();
  j[mod][key] = value;
  const std::string text = j.dump(2);
  write_file_atomic(modcfg_path(), text.data(), text.size());
}
bool mod_present(const char* id) { return file_exists(gUserDir + "/mods/" + id + "/mod.json"); }
bool mod_enabled(const char* id) {
  const std::string path = gUserDir + "/mods/" + id + "/mod.json";
  if (!file_exists(path)) return false;
  return json_file(path).value("enabled", true);
}
void mod_set_enabled(const char* id, bool on) {
  const std::string path = gUserDir + "/mods/" + id + "/mod.json";
  if (!file_exists(path)) return;
  json j = json_file(path);
  j["enabled"] = on;
  const std::string text = j.dump(2);
  write_file_atomic(path, text.data(), text.size());
}

// ---------------------------------------------------------------- live graphics
const float kScales[10] = {0.f, 1.f, 1.5f, 2.f, 2.5f, 3.f, 4.f, 5.f, 6.f, 8.f};
static const float kFsrRatio[] = {1.0f, 1.3f, 1.5f, 1.7f, 2.0f};
const int kAniso[5] = {16, 8, 4, 2, 1};
const int kRumble[4] = {0, 35, 65, 100};
const char* const kFilterNames[21] = {"Off",        "Vivid",    "Warm",     "Cool",    "Noir",  "Sepia",  "Faded Film",
                                      "Dramatic",   "Pastel",   "Handheld", "Remaster", "Glow", "Cinematic",
                                      "Golden Hour", "Toon",    "Sketch",   "CRT",     "Pixel", "VHS",
                                      "Night Vision", "Clarity"};

float auto_scale() {
  const AuroraWindowSize size = aurora_get_window_size();
  const float h = static_cast<float>(size.native_fb_height > 0 ? size.native_fb_height : size.fb_height);
  return std::clamp(std::round(h / 480.f * 4.f) / 4.f, 1.f, 8.f);
}
extern "C" void aurora_fh_set_temporal(int kind, int quality, float outScale, float ratio);
extern "C" int aurora_fh_temporal_support(void);
#ifdef _WIN32
extern "C" void aurora_fh_temporal_dir(const wchar_t* dir);
#endif
// "upscaler": 0 off, 1 DLSS, 2 FSR. "upscale_q": 0 native (FSR only), 1 quality, 2 balanced, 3 performance.
static const float kTemporalRatio[] = {1.0f, 1.5f, 1.7f, 2.0f};
int upscaler_support() { return aurora_fh_temporal_support(); }
int upscaler_kind() {
  const int kind = clampi(cfg("upscaler", 0), 0, 2);
  return kind != 0 && (upscaler_support() & kind) != 0 ? kind : 0;
}
// Called every frame: a card or driver that refuses gets its full resolution back instead of a small, stretched picture.
void upscaler_tick() {
  static int sSeen = -1;
  const int now = upscaler_support();
  if (sSeen > now && cfg("upscaler", 0) != 0 && upscaler_kind() == 0) {
    toast(cfg("upscaler", 0) == 1 ? "DLSS doesn't work on this PC. It has been switched off." : "FSR doesn't work on this PC. It has been switched off.", 5.0);
    cfg_set("upscaler", 0);
    apply_scale();
  }
  sSeen = now;
}
void apply_scale() {
  const int si = clampi(cfg("scale", 0), 0, 9);
  const int fm = clampi(cfg("fsr_mode", 0), 0, 4);
  const float base = si == 0 ? auto_scale() : kScales[si];
  static const float kSuper[] = {1.f, 1.5f, 2.f, 3.f};
  const float super = kSuper[clampi(cfg("ssaa", 0), 0, 3)];  // render above the screen's resolution, then shrink
  float eff = std::min(8.f, base * super);
  const int kind = upscaler_kind();
  if (kind != 0) {
    const int q = clampi(cfg("upscale_q", 1), kind == 1 ? 1 : 0, 3);  // DLSS has no native mode (DLAA) any more
#ifdef _WIN32
    aurora_fh_temporal_dir(std::filesystem::path(std::u8string(gUserDir.begin(), gUserDir.end())).c_str());
#endif
    aurora_fh_set_temporal(kind, q, eff, kTemporalRatio[q]);
    eff /= kTemporalRatio[q];
  } else {
    aurora_fh_set_temporal(0, 0, eff, 1.0f);
    if (fm > 0) eff = std::max(1.0f, std::round(eff / kFsrRatio[fm] * 100.f) / 100.f);
  }
  FH_NAT(nativeSetUpscaler)(nullptr, nullptr, fm > 0 && kind == 0 ? (cfg("fsr_sharp", 1) == 1 ? 1 : 2) : 0);
  FH_NAT(nativeSetRenderScale)(nullptr, nullptr, std::clamp(eff, 0.5f, 8.0f));
}
void apply_fullscreen() {
  if (SDL_Window* w = aurora_get_window()) SDL_SetWindowFullscreen(w, cfg("fullscreen", 1) != 0);
}
void apply_filters() {
  FH_NAT(nativeSetScreenFilter)(nullptr, nullptr, clampi(cfg("screen_filter", 0), 0, 20));
  FH_NAT(nativeSetFilterStrength)(nullptr, nullptr, clampi(cfg("filter_pct", 70) / 5, 1, 20) * 5);
  FH_NAT(nativeSetFilter2)(nullptr, nullptr, clampi(cfg("screen_filter2", 0), 0, 20),
                           clampi(cfg("filter2_pct", 70) / 5, 1, 20) * 5);
}
float refl_strength(int which, int index) {
  static const float rec[] = {0.85f, 0.8f, 0.85f};
  index = clampi(index, 0, 11);
  if (index == 0) return rec[which];
  return index == 1 ? 0.f : (index - 1) * 0.1f;
}
extern "C" void aurora_fh_set_frame_limit(int limit, long long periodNs);
extern "C" void fhConfigSetFrameLimit(int limit, long long periodNs);
float display_hz() {
  SDL_DisplayID d = 0;
  if (SDL_Window* w = aurora_get_window()) d = SDL_GetDisplayForWindow(w);
  if (d == 0) d = SDL_GetPrimaryDisplay();
  const SDL_DisplayMode* m = d != 0 ? SDL_GetCurrentDisplayMode(d) : nullptr;
  return m != nullptr ? m->refresh_rate : 0.f;
}
// "fps_rate" picks one of these rates (2026-12-28). It replaced "fps120" (0 = 60, 1 = 120, 2 = match the
// display); fps_default() carries an old choice over until a new one is saved.
static constexpr int kFpsRates[] = {60, 90, 120, 144, 165, 200, 240};
static constexpr int kFpsCount = static_cast<int>(sizeof(kFpsRates) / sizeof(kFpsRates[0]));
int fps_default() {
  const int old = clampi(cfg("fps120", 0), 0, 2);
  if (old == 1) return 2;
  if (old == 2) {
    const float hz = display_hz();
    int best = 0;
    if (hz >= 90.f)
      for (int i = 1; i < kFpsCount; ++i)
        if (std::fabs(hz - static_cast<float>(kFpsRates[i])) < std::fabs(hz - static_cast<float>(kFpsRates[best]))) best = i;
    return best;
  }
  return 0;
}
int fps_limit(long long* periodNs) {
  if (periodNs) *periodNs = 0;
  int rate = 0;
  if (const char* test = std::getenv("FOXHOLLOW_PC_TEST_FPS")) {  // test runs only: any rate, whatever the setting
    const int hz = std::atoi(test);
    if (hz >= 60 && hz <= 240) rate = hz;
  }
  if (rate == 0) rate = kFpsRates[clampi(cfg("fps_rate", fps_default()), 0, kFpsCount - 1)];
  if (rate == 60) return 60;
  // A "144 Hz" screen really runs at 143.86 or so: follow the screen's exact rate when it is that close.
  const double hz = static_cast<double>(display_hz());
  if (periodNs) *periodNs = static_cast<long long>(1000000000.0 / (std::fabs(hz - rate) < rate * 0.01 ? hz : rate));
  return rate;
}
std::vector<std::string> fps_options() {
  std::vector<std::string> names;
  for (const int rate : kFpsRates) names.push_back(std::to_string(rate) + " FPS");
  return names;
}
void apply_fps() {
  long long period = 0;
  const int limit = fps_limit(&period);
  fhConfigSetFrameLimit(limit, period);
  aurora_fh_set_frame_limit(limit, period);
}
extern "C" void aurora_fh_postfx_pc(int ao, int bloom, int contact);
extern "C" void fhConfigSetEnhance(int drawDistPct, int shadowHigh);
void apply_enhance() {
  static const int kDist[] = {100, 150, 200, 300};
  aurora_fh_postfx_pc(0, 0, 0);  // ambient occlusion, bloom and sun contact shadows were removed (they looked wrong)
  fhConfigSetEnhance(kDist[clampi(cfg("draw_dist", 0), 0, 3)], cfg("shadow_hq", 0));
}

extern "C" void fhAudioSetUserVolumes(int master, int music, int voices, int effects, const int* sfxPct);
void apply_audio() {
  auto v = [](const char* key) { return clampi(cfg(key, 10), 0, 10) * 10; };
  // order: FH_SFX_USER_* in foxhollow_config.h
  const int sfx[5] = {v("vol_world"), v("vol_player"), v("vol_tricky"), v("vol_enemy"), v("vol_menu")};
  fhAudioSetUserVolumes(v("vol_master"), v("vol_music"), v("vol_voice"), v("vol_sfx"), sfx);
}
extern "C" float gFhHudSpread;
void apply_hud_spread() { gFhHudSpread = 1.f - 0.25f * static_cast<float>(clampi(cfg("hud_spread", 0), 0, 4)); }
extern "C" void aurora_fh_set_hdr(int on, int paperNits, float highlight);
extern "C" void aurora_fh_set_smooth_gradients(int on);
void apply_hdr() {
  static const int kPaper[] = {0, 100, 150, 200, 250, 300};
  static const float kHighlight[] = {1.5f, 2.2f, 3.5f};
  aurora_fh_set_hdr(cfg("hdr", 0) != 0 ? 1 : 0, kPaper[clampi(cfg("hdr_white", 0), 0, 5)],
                    kHighlight[clampi(cfg("hdr_highlights", 1), 0, 2)]);
  aurora_fh_set_smooth_gradients(cfg("smooth_skies", 1) != 0 ? 1 : 0);
}
void apply_all_live() {
  apply_hdr();
  apply_hud_spread();
  apply_audio();
  apply_scale();
  apply_enhance();
  apply_fps();
  FH_NAT(nativeSetAniso)(nullptr, nullptr, kAniso[clampi(cfg("aniso", 0), 0, 4)]);
  apply_filters();
  FH_NAT(nativeSetRumble)(nullptr, nullptr, kRumble[clampi(cfg("rumble_lvl", 3), 0, 3)]);
  FH_NAT(nativeSetKrystalSwap)(nullptr, nullptr, extra_options() && am(12) != 0 ? 1 : 0);
  aurora_enable_vsync(cfg("vsync", 1) != 0);
}

// ---------------------------------------------------------------- disc
std::string disc_problem(const std::string& path) {
  if (path.empty()) return "No disc selected";
  const long long size = file_size(path);
  if (size < 0) return "File not found";
  if (size < 1024 * 1024) return "That file is too small to be a game disc";
  SDL_IOStream* io = SDL_IOFromFile(path.c_str(), "rb");
  if (!io) return "The file can't be opened";
  unsigned char head[32] = {};
  const size_t got = SDL_ReadIO(io, head, sizeof(head));
  SDL_CloseIO(io);
  if (got == sizeof(head) && head[28] == 0xC2 && head[29] == 0x33 && head[30] == 0x9F && head[31] == 0x3D) {
    if (std::memcmp(head, "GSA", 3) != 0) return "That GameCube disc is not Star Fox Adventures";
  }
  return "";
}
namespace {
std::set<std::string> sOurEnv;
}
std::string disc_path() {
  if (const char* e = std::getenv("FOXHOLLOW_DISC"); e != nullptr && e[0] != '\0' && sOurEnv.count("FOXHOLLOW_DISC") == 0)
    return e;  // set from outside (command line, shortcut): that wins
  const std::string saved = cfg_str("disc", "");
  if (!saved.empty() && file_exists(saved)) return saved;
  const std::string local = gBaseDir + "game.iso";
  if (file_exists(local)) return local;
  const std::string local2 = gBaseDir + "game.rvz";
  if (file_exists(local2)) return local2;
  std::ifstream in(gUserDir + "/disc_path.txt");
  std::string line;
  if (in && std::getline(in, line)) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (file_exists(line)) return line;
  }
  return "";
}

// ---------------------------------------------------------------- controls.json (gamepad remap + keyboard)
namespace {
struct NativeName {
  int code;
  const char* id;
  const char* label;
};
const NativeName kNative[] = {
    {SDL_GAMEPAD_BUTTON_SOUTH, "south", "A / Cross"},
    {SDL_GAMEPAD_BUTTON_EAST, "east", "B / Circle"},
    {SDL_GAMEPAD_BUTTON_WEST, "west", "X / Square"},
    {SDL_GAMEPAD_BUTTON_NORTH, "north", "Y / Triangle"},
    {SDL_GAMEPAD_BUTTON_BACK, "back", "Back / Select"},
    {SDL_GAMEPAD_BUTTON_GUIDE, "guide", "Guide"},
    {SDL_GAMEPAD_BUTTON_START, "start", "Start"},
    {SDL_GAMEPAD_BUTTON_LEFT_STICK, "leftstick", "L3"},
    {SDL_GAMEPAD_BUTTON_RIGHT_STICK, "rightstick", "R3"},
    {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "leftshoulder", "LB / L1"},
    {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "rightshoulder", "RB / R1"},
    {SDL_GAMEPAD_BUTTON_DPAD_UP, "dpup", "D-Pad Up"},
    {SDL_GAMEPAD_BUTTON_DPAD_DOWN, "dpdown", "D-Pad Down"},
    {SDL_GAMEPAD_BUTTON_DPAD_LEFT, "dpleft", "D-Pad Left"},
    {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, "dpright", "D-Pad Right"},
    {SDL_GAMEPAD_BUTTON_MISC1, "misc1", "Share / Capture"},
    {SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, "", "Paddle 1"},
    {SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, "", "Paddle 2"},
    {SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2, "", "Paddle 3"},
    {SDL_GAMEPAD_BUTTON_LEFT_PADDLE2, "", "Paddle 4"},
    {100, "lefttrigger", "LT / L2"},
    {101, "righttrigger", "RT / R2"},
};
} // namespace
const char* pad_button_label(int button) {
  for (const auto& n : kNative) if (n.code == button) return n.label;
  return "Button";
}
const char* native_button_id(int button) {
  for (const auto& n : kNative) if (n.code == button) return n.id;
  return "";
}
void write_controls_json() {
  static const char* const gcButtons[] = {"A", "B", "X", "Y", "Z", "Start", "Up", "Down", "Left", "Right"};
  json root;
  root["version"] = 1;
  json pad = json::object();
  json buttons = json::object();
  const int prof = cfg("pad_prof", 0);
  if (prof == 3) {  // Nintendo layout: A/B and X/Y sit the other way round
    buttons["A"] = "east";
    buttons["B"] = "south";
    buttons["X"] = "north";
    buttons["Y"] = "west";
  } else {
    // Every other layout: the game's A/B/X/Y sit on the buttons with the same letters (PlayStation: Cross, Circle,
    // Square, Triangle). Without this an Xbox pad would get the game's B on X and X on B.
    buttons["A"] = "south";
    buttons["B"] = "east";
    buttons["X"] = "west";
    buttons["Y"] = "north";
  }
  for (const char* gc : gcButtons) {
    const int v = cfg(std::string("padmap_") + gc, -1);
    if (v == -2) buttons[gc] = nullptr;
    else if (v >= 0 && native_button_id(v)[0] != '\0' && v < 100) buttons[gc] = native_button_id(v);
  }
  if (!buttons.empty()) pad["buttons"] = buttons;
  json triggers = json::object();
  for (const char* t : {"L", "R"}) {
    const int v = cfg(std::string("padmap_") + t, -1);
    if (v >= 0 && native_button_id(v)[0] != '\0') triggers[t] = native_button_id(v);
  }
  if (!triggers.empty()) pad["triggers"] = triggers;
  if (cfg("pad_swap_sticks", 0)) pad["sticks"] = {{"main", "right"}, {"c", "left"}};
  if (!pad.empty()) root["gamepad"] = pad;
  // Keyboard and mouse are read by fhpc_kbm.cpp, not through this file.
  const std::string text = root.dump(2);
  write_file_atomic(gUserDir + "/controls.json", text.data(), text.size());
}

// ---------------------------------------------------------------- environment for the game
namespace {
void env_put(const char* name, const std::string& value) {
  const char* cur = std::getenv(name);
  const bool ours = sOurEnv.count(name) != 0;
  if (cur != nullptr && cur[0] != '\0' && !ours) return;  // set from outside: leave it alone
  sOurEnv.insert(name);
#ifdef _WIN32
  _putenv_s(name, value.c_str());
#else
  setenv(name, value.c_str(), 1);
#endif
}
} // namespace
void env_export_ours() {
  std::string list;
  for (const auto& name : sOurEnv) list += name + ";";
#ifdef _WIN32
  _putenv_s("FOXHOLLOW_PC_OURS", list.c_str());
#else
  setenv("FOXHOLLOW_PC_OURS", list.c_str(), 1);
#endif
}
void apply_env(bool firstTime) {
  if (firstTime) {
    if (const char* ours = std::getenv("FOXHOLLOW_PC_OURS")) {
      std::string name;
      for (const char* p = ours; *p; ++p) {
        if (*p == ';') { if (!name.empty()) sOurEnv.insert(name); name.clear(); }
        else name += *p;
      }
    }
  }
  static const char* styles[] = {"wide", "20x9", "narrow", "21x9", "32x9", "match"};
  static const char* langs[] = {"en", "fr", "de", "it", "es"};
  static const char* renderers[] = {"auto", "d3d12", "vulkan", "d3d11"};
  env_put("FOXHOLLOW_SCREEN_STYLE", styles[clampi(cfg("aspect", 0), 0, 5)]);
  env_put("FOXHOLLOW_FULLSCREEN", cfg("fullscreen", 1) ? "1" : "0");
  env_put("FOXHOLLOW_VSYNC", cfg("vsync", 1) ? "1" : "0");
  env_put("FOXHOLLOW_RENDER_SCALE", "3.0");
  env_put("FOXHOLLOW_FRAME_LIMIT", std::to_string(fps_limit(nullptr)));
  env_put("FOXHOLLOW_HOLD_A", cfg("hold_a", 0) ? "1" : "0");
  env_put("FOXHOLLOW_ANISO", std::to_string(kAniso[clampi(cfg("aniso", 0), 0, 4)]));
  env_put("FOXHOLLOW_HD_TEXTURES", cfg("hd_tex", 1) ? "1" : "0");
  env_put("FOXHOLLOW_CUSTOM_TEXTURES", cfg("custom_tex", 1) ? "1" : "0");
  env_put("FOXHOLLOW_LANGUAGE", langs[clampi(cfg("language", 0), 0, 4)]);
  env_put("FOXHOLLOW_RENDERER", renderers[clampi(cfg("renderer", 0), 0, 3)]);
  {
    const int fm = clampi(cfg("fsr_mode", 0), 0, 4);
    env_put("FOXHOLLOW_UPSCALER", fm == 0 ? "off" : (cfg("fsr_sharp", 1) == 1 ? "fsr" : "lite"));
  }
  env_put("FOXHOLLOW_MEMORY_CARD", gUserDir + "/MemoryCardA.USA.raw");
  env_put("FOXHOLLOW_AUTOSAVE", gUserDir + "/autosave.bin");
  env_put("FOXHOLLOW_LIST_LOG", gUserDir + "/list_damage.txt");
  {
    const std::string disc = disc_path();
    if (!disc.empty()) env_put("FOXHOLLOW_DISC", disc);
  }
  write_controls_json();
  env_put("FOXHOLLOW_CONTROLS", gUserDir + "/controls.json");
  if (firstTime) {
    cfg_set("am_1", 0);  // the free camera always starts off, like on Android
  }
  am_write();
  if (mod_present("dev.foxhollow.reflections")) {
    static const char* kRefl = "dev.foxhollow.reflections";
    static const char* q[] = {"low", "medium", "high"};
    modcfg_set(kRefl, "enabled", cfg("refl_on", 1) == 1);
    modcfg_set(kRefl, "quality", q[clampi(cfg("refl_q", 2), 0, 2)]);
    modcfg_set(kRefl, "floorStrength", refl_strength(0, cfg("refl_floor", 0)));
    modcfg_set(kRefl, "waterStrength", refl_strength(1, cfg("refl_water", 0)));
    modcfg_set(kRefl, "iceStrength", refl_strength(2, cfg("refl_ice", 0)));
  }
}

// ---------------------------------------------------------------- input
Pad gPad, gPadPrev;
namespace {
bool sKeyPrev[SDL_SCANCODE_COUNT] = {};
bool sKeyNow[SDL_SCANCODE_COUNT] = {};
SDL_Gamepad* sGyroPad = nullptr;
float sGyroYaw = 0, sGyroPitch = 0;
Uint64 sGyroLastNs = 0;
bool sGyroWasOn = false;
} // namespace
void poll_input() {
  gPadPrev = gPad;
  gPad = Pad{};
  sGyroPad = nullptr;
  int n = 0;
  if (SDL_JoystickID* ids = SDL_GetGamepads(&n)) {
    for (int i = 0; i < n; ++i) {
      SDL_Gamepad* g = SDL_GetGamepadFromID(ids[i]);
      if (!g) continue;
      if (!gPad.connected) {
        gPad.connected = true;
        if (const char* name = SDL_GetGamepadName(g)) gPad.name = name;
      }
      if (!sGyroPad && SDL_GamepadHasSensor(g, SDL_SENSOR_GYRO)) sGyroPad = g;
      for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b)
        gPad.b[b] = gPad.b[b] || SDL_GetGamepadButton(g, static_cast<SDL_GamepadButton>(b));
      auto ax = [&](SDL_GamepadAxis a) { return SDL_GetGamepadAxis(g, a) / 32767.f; };
      auto pick = [](float& dst, float v) { if (std::fabs(v) > std::fabs(dst)) dst = v; };
      pick(gPad.lx, ax(SDL_GAMEPAD_AXIS_LEFTX));
      pick(gPad.ly, ax(SDL_GAMEPAD_AXIS_LEFTY));
      pick(gPad.rx, ax(SDL_GAMEPAD_AXIS_RIGHTX));
      pick(gPad.ry, ax(SDL_GAMEPAD_AXIS_RIGHTY));
      pick(gPad.lt, ax(SDL_GAMEPAD_AXIS_LEFT_TRIGGER));
      pick(gPad.rt, ax(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
    }
    SDL_free(ids);
  }
  std::memcpy(sKeyPrev, sKeyNow, sizeof(sKeyNow));
  int nk = 0;
  const bool* keys = SDL_GetKeyboardState(&nk);
  SDL_Window* w = aurora_get_window();
  const bool focused = w && (SDL_GetWindowFlags(w) & SDL_WINDOW_INPUT_FOCUS);
  for (int i = 0; i < SDL_SCANCODE_COUNT; ++i) sKeyNow[i] = focused && keys && i < nk && keys[i];
}
bool pad_down(SDL_GamepadButton b) { return gPad.b[b]; }
bool pad_hit(SDL_GamepadButton b) { return gPad.b[b] && !gPadPrev.b[b]; }
bool pad_released(SDL_GamepadButton b) { return !gPad.b[b] && gPadPrev.b[b]; }
bool key_down(SDL_Scancode k) { return sKeyNow[k]; }
bool key_hit(SDL_Scancode k) { return sKeyNow[k] && !sKeyPrev[k]; }
int any_pad_hit() {
  for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b)
    if (gPad.b[b] && !gPadPrev.b[b]) return b;
  if (gPad.lt > 0.55f && gPadPrev.lt <= 0.55f) return 100;
  if (gPad.rt > 0.55f && gPadPrev.rt <= 0.55f) return 101;
  return -1;
}
int any_key_hit() {
  for (int k = 4; k < SDL_SCANCODE_COUNT; ++k)
    if (sKeyNow[k] && !sKeyPrev[k]) return k;
  return 0;
}
// Gyro aiming from a controller with a gyroscope (DualSense, DualShock 4, Switch Pro...). Same maths as the
// phone version: the angles are integrated here and the game takes an offset from where an aim started.
void gyro_tick() {
  static const float fullDeg[] = {30.f, 20.f, 12.f, 8.f};
  const bool on = cfg("gyro_on", 0) != 0 && sGyroPad != nullptr;
  const float full = fullDeg[clampi(cfg("gyro_sens", 1), 0, 3)];
  if (!on) {
    if (sGyroWasOn) FH_NAT(nativeSetGyro)(nullptr, nullptr, 0, 0.f, 0.f, full);
    sGyroWasOn = false;
    sGyroLastNs = 0;
    return;
  }
  if (!SDL_GamepadSensorEnabled(sGyroPad, SDL_SENSOR_GYRO)) SDL_SetGamepadSensorEnabled(sGyroPad, SDL_SENSOR_GYRO, true);
  float data[3] = {};
  const Uint64 now = SDL_GetTicksNS();
  if (SDL_GetGamepadSensorData(sGyroPad, SDL_SENSOR_GYRO, data, 3) && sGyroLastNs != 0) {
    const float dt = (now - sGyroLastNs) * 1e-9f;
    if (dt > 0.f && dt < 0.1f) {
      sGyroYaw += -data[1] * dt * 57.29578f;
      sGyroPitch += data[0] * dt * 57.29578f;
    }
  }
  sGyroLastNs = now;
  sGyroWasOn = true;
  const int flags = 1 | (cfg("gyro_inv_x", 0) ? 2 : 0) | (cfg("gyro_inv_y", 0) ? 4 : 0);
  FH_NAT(nativeSetGyro)(nullptr, nullptr, flags, sGyroYaw, sGyroPitch, full);
}

// ---------------------------------------------------------------- zip
namespace {
void put16(std::vector<unsigned char>& o, unsigned v) { o.push_back(v & 255); o.push_back((v >> 8) & 255); }
void put32(std::vector<unsigned char>& o, unsigned long v) { put16(o, v & 0xFFFF); put16(o, (v >> 16) & 0xFFFF); }
unsigned get16(const unsigned char* p) { return p[0] | (p[1] << 8); }
unsigned long get32(const unsigned char* p) { return get16(p) | (static_cast<unsigned long>(get16(p + 2)) << 16); }
} // namespace
bool zip_write(const std::string& path, const std::vector<ZipEntry>& entries) {
  std::vector<unsigned char> out, central;
  const std::time_t t = std::time(nullptr);
  unsigned dosTime = 0, dosDate = 0x21;
  if (const std::tm* tm = std::localtime(&t)) {
    dosTime = (tm->tm_hour << 11) | (tm->tm_min << 5) | (tm->tm_sec / 2);
    dosDate = ((tm->tm_year - 80) << 9) | ((tm->tm_mon + 1) << 5) | tm->tm_mday;
  }
  for (const auto& e : entries) {
    std::vector<unsigned char> packed(compressBound(static_cast<uLong>(e.data.size())) + 16);
    z_stream zs{};
    if (deflateInit2(&zs, 6, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) != Z_OK) return false;
    zs.next_in = const_cast<Bytef*>(e.data.data());
    zs.avail_in = static_cast<uInt>(e.data.size());
    zs.next_out = packed.data();
    zs.avail_out = static_cast<uInt>(packed.size());
    const int r = deflate(&zs, Z_FINISH);
    const size_t packedSize = zs.total_out;
    deflateEnd(&zs);
    if (r != Z_STREAM_END) return false;
    const unsigned long crc = crc32(0L, e.data.data(), static_cast<uInt>(e.data.size()));
    const unsigned long offset = static_cast<unsigned long>(out.size());
    auto header = [&](std::vector<unsigned char>& o, bool isCentral) {
      put32(o, isCentral ? 0x02014b50 : 0x04034b50);
      if (isCentral) put16(o, 20);
      put16(o, 20);
      put16(o, 0x0800);  // UTF-8 names
      put16(o, 8);
      put16(o, dosTime);
      put16(o, dosDate);
      put32(o, crc);
      put32(o, static_cast<unsigned long>(packedSize));
      put32(o, static_cast<unsigned long>(e.data.size()));
      put16(o, static_cast<unsigned>(e.name.size()));
      put16(o, 0);
      if (isCentral) {
        put16(o, 0);
        put16(o, 0);
        put16(o, 0);
        put32(o, 0);
        put32(o, offset);
      }
      o.insert(o.end(), e.name.begin(), e.name.end());
    };
    header(out, false);
    out.insert(out.end(), packed.begin(), packed.begin() + packedSize);
    header(central, true);
  }
  const unsigned long cdOffset = static_cast<unsigned long>(out.size());
  out.insert(out.end(), central.begin(), central.end());
  put32(out, 0x06054b50);
  put16(out, 0);
  put16(out, 0);
  put16(out, static_cast<unsigned>(entries.size()));
  put16(out, static_cast<unsigned>(entries.size()));
  put32(out, static_cast<unsigned long>(central.size()));
  put32(out, cdOffset);
  put16(out, 0);
  return write_file_atomic(path, out.data(), out.size());
}
bool zip_read(const std::string& path, std::vector<ZipEntry>& outEntries,
              const std::function<bool(const std::string&)>& want, size_t maxFileBytes) {
  std::vector<unsigned char> z;
  if (!read_file(path, z) || z.size() < 22) return false;
  size_t eocd = std::string::npos;
  for (size_t i = z.size() - 22;; --i) {
    if (get32(&z[i]) == 0x06054b50) { eocd = i; break; }
    if (i == 0 || z.size() - i > 70000) break;
  }
  if (eocd == std::string::npos) return false;
  const unsigned count = get16(&z[eocd + 10]);
  size_t p = get32(&z[eocd + 16]);
  for (unsigned i = 0; i < count; ++i) {
    if (p + 46 > z.size() || get32(&z[p]) != 0x02014b50) return false;
    const unsigned method = get16(&z[p + 10]);
    const size_t csize = get32(&z[p + 20]), usize = get32(&z[p + 24]);
    const unsigned nameLen = get16(&z[p + 28]), extraLen = get16(&z[p + 30]), commentLen = get16(&z[p + 32]);
    const size_t local = get32(&z[p + 42]);
    if (p + 46 + nameLen > z.size()) return false;
    std::string name(reinterpret_cast<const char*>(&z[p + 46]), nameLen);
    for (char& c : name) if (c == '\\') c = '/';
    p += 46 + nameLen + extraLen + commentLen;
    if (name.empty() || name.back() == '/' || !want(name)) continue;
    if (usize > maxFileBytes || local + 30 > z.size() || get32(&z[local]) != 0x04034b50) continue;
    const size_t dataAt = local + 30 + get16(&z[local + 26]) + get16(&z[local + 28]);
    if (dataAt + csize > z.size()) continue;
    ZipEntry e;
    e.name = name;
    if (method == 0) {
      e.data.assign(z.begin() + dataAt, z.begin() + dataAt + csize);
    } else if (method == 8) {
      e.data.resize(usize);
      z_stream zs{};
      if (inflateInit2(&zs, -15) != Z_OK) continue;
      zs.next_in = &z[dataAt];
      zs.avail_in = static_cast<uInt>(csize);
      zs.next_out = e.data.data();
      zs.avail_out = static_cast<uInt>(usize);
      const int r = inflate(&zs, Z_FINISH);
      inflateEnd(&zs);
      if (r != Z_STREAM_END && !(usize == 0 && r == Z_BUF_ERROR)) continue;
    } else {
      continue;
    }
    outEntries.push_back(std::move(e));
  }
  return true;
}

// ---------------------------------------------------------------- saves backup (same zip layout as the phone app)
namespace {
const char* const kSaveFiles[] = {"MemoryCardA.USA.raw", "autosave.bin",        "achievements.dat",
                                  "quicksave_slot1.bin", "quicksave_slot2.bin", "quicksave_slot3.bin"};
const char* const kBackupMarker = "pocket-hollow-backup.txt";  // the name the Android app looks for: backups work on both
const char* const kOldBackupMarker = "thornhollow-backup.txt";
void collect_saves(std::vector<ZipEntry>& entries) {
  for (const char* name : kSaveFiles) {
    ZipEntry e;
    e.name = name;
    if (read_file(gUserDir + "/" + name, e.data)) entries.push_back(std::move(e));
  }
  const std::string gciDir = gUserDir + "/USA/Card A";
  int count = 0;
  if (char** names = SDL_GlobDirectory(gciDir.c_str(), "*.gci", SDL_GLOB_CASEINSENSITIVE, &count)) {
    for (int i = 0; i < count; ++i) {
      ZipEntry e;
      e.name = std::string("USA/Card A/") + names[i];
      if (read_file(gciDir + "/" + names[i], e.data)) entries.push_back(std::move(e));
    }
    SDL_free(names);
  }
}
std::string stamp(const char* fmt) {
  const std::time_t t = std::time(nullptr);
  char b[48] = "now";
  if (const std::tm* tm = std::localtime(&t)) std::strftime(b, sizeof(b), fmt, tm);
  return b;
}
} // namespace
std::string saves_export(const std::string& zipPath) {
  std::vector<ZipEntry> entries;
  collect_saves(entries);
  if (entries.empty()) return "There are no saves to back up yet";
  ZipEntry marker;
  marker.name = kBackupMarker;
  const std::string text = "Thornhollow save backup\n" + stamp("%Y-%m-%d %H:%M") + "\n";
  marker.data.assign(text.begin(), text.end());
  entries.insert(entries.begin(), std::move(marker));
  return zip_write(zipPath, entries) ? "" : "The backup file could not be written";
}
std::string saves_import(const std::string& zipPath) {
  std::vector<ZipEntry> entries;
  const auto allowed = [](const std::string& name) {
    if (name == kBackupMarker || name == kOldBackupMarker) return true;
    for (const char* f : kSaveFiles) if (name == f) return true;
    return name.size() > 15 && name.compare(0, 11, "USA/Card A/") == 0 && name.find('/', 11) == std::string::npos &&
           name.find("..") == std::string::npos && name.size() > 4 &&
           SDL_strcasecmp(name.c_str() + name.size() - 4, ".gci") == 0;
  };
  if (!zip_read(zipPath, entries, allowed, 64u * 1024u * 1024u)) return "That file is not a readable zip";
  bool marker = false, hasGci = false;
  size_t saveFiles = 0;
  for (const auto& e : entries) {
    if (e.name == kBackupMarker || e.name == kOldBackupMarker) marker = true;
    else {
      ++saveFiles;
      if (e.name.compare(0, 4, "USA/") == 0) hasGci = true;
    }
  }
  if (!marker) return "That zip is not a Thornhollow save backup";
  if (saveFiles == 0) return "The backup has no save files in it";
  // Keep what is there now, in case this was a mistake.
  std::vector<ZipEntry> current;
  collect_saves(current);
  if (!current.empty()) {
    SDL_CreateDirectory((gUserDir + "/backups").c_str());
    ZipEntry m;
    m.name = kBackupMarker;
    const std::string text = "Thornhollow save backup (made before an import)\n";
    m.data.assign(text.begin(), text.end());
    current.insert(current.begin(), std::move(m));
    if (!zip_write(gUserDir + "/backups/pre-import_" + stamp("%Y-%m-%d_%H%M%S") + ".zip", current))
      return "Could not back up the current saves, so nothing was changed";
  }
  if (hasGci) remove_tree(gUserDir + "/USA/Card A");
  for (const char* f : {"quicksave_slot1.bin", "quicksave_slot2.bin", "quicksave_slot3.bin", "autosave.bin",
                        "resume_slot1.bin", "resume_slot2.bin", "resume_slot3.bin"})
    SDL_RemovePath((gUserDir + "/" + f).c_str());
  SDL_CreateDirectory((gUserDir + "/USA").c_str());
  SDL_CreateDirectory((gUserDir + "/USA/Card A").c_str());
  for (const auto& e : entries) {
    if (e.name == kBackupMarker || e.name == kOldBackupMarker) continue;
    if (!write_file_atomic(gUserDir + "/" + e.name, e.data.data(), e.data.size())) return "Could not write " + e.name;
  }
  return "";
}

// ---------------------------------------------------------------- custom texture pack
std::string custom_pack_import(const std::string& zipPath, int* outCount) {
  std::vector<ZipEntry> entries;
  const auto wanted = [](const std::string& name) {
    const size_t slash = name.find_last_of('/');
    const std::string base = slash == std::string::npos ? name : name.substr(slash + 1);
    if (base.size() < 10 || SDL_strncasecmp(base.c_str(), "tex1_", 5) != 0) return false;
    const char* ext = base.c_str() + base.size() - 4;
    return SDL_strcasecmp(ext, ".png") == 0 || SDL_strcasecmp(ext, ".dds") == 0;
  };
  if (!zip_read(zipPath, entries, wanted, 256u * 1024u * 1024u)) return "That file is not a readable zip";
  if (entries.empty()) return "No tex1_*.png or .dds textures were found in that zip";
  const std::string dir = gUserDir + "/mods/zz.custom-textures";
  remove_tree(dir);
  SDL_CreateDirectory((gUserDir + "/mods").c_str());
  SDL_CreateDirectory(dir.c_str());
  SDL_CreateDirectory((dir + "/textures").c_str());
  int n = 0;
  for (const auto& e : entries) {
    const size_t slash = e.name.find_last_of('/');
    const std::string base = slash == std::string::npos ? e.name : e.name.substr(slash + 1);
    if (SDL_SaveFile((dir + "/textures/" + base).c_str(), e.data.data(), e.data.size())) ++n;
  }
  std::string packName = zipPath;
  for (char& c : packName) if (c == '\\') c = '/';
  const size_t slash = packName.find_last_of('/');
  if (slash != std::string::npos) packName = packName.substr(slash + 1);
  json mod = {{"id", "zz.custom-textures"}, {"name", packName},       {"version", "1.0.0"},
              {"author", "Imported"},       {"description", "Custom texture pack imported in the launcher"},
              {"enabled", true},            {"textures", n}};
  const std::string text = mod.dump(2);
  write_file_atomic(dir + "/mod.json", text.data(), text.size());
  cfg_set("custom_tex", 1);
  if (outCount) *outCount = n;
  return "";
}
void custom_pack_remove() { remove_tree(gUserDir + "/mods/zz.custom-textures"); }

// ---------------------------------------------------------------- file dialogs
namespace {
std::mutex sDialogMutex;
bool sDialogBusy = false, sDialogReady = false;
std::string sDialogResult;
std::function<void(std::string)> sDialogDone;
SDL_DialogFileFilter sDialogFilter;
std::string sDialogFilterName, sDialogPattern, sDialogDefault;
void SDLCALL dialog_callback(void*, const char* const* files, int) {
  std::lock_guard lock{sDialogMutex};
  sDialogResult = (files && files[0]) ? files[0] : "";
  sDialogReady = true;
}
bool dialog_begin(const char* filterName, const char* pattern, std::function<void(std::string)> done) {
  std::lock_guard lock{sDialogMutex};
  if (sDialogBusy) return false;
  sDialogBusy = true;
  sDialogReady = false;
  sDialogDone = std::move(done);
  sDialogFilterName = filterName;
  sDialogPattern = pattern;
  sDialogFilter = {sDialogFilterName.c_str(), sDialogPattern.c_str()};
  return true;
}
} // namespace
void dialog_open(const char*, const char* filterName, const char* pattern, std::function<void(std::string)> done) {
  if (!dialog_begin(filterName, pattern, std::move(done))) return;
  SDL_ShowOpenFileDialog(dialog_callback, nullptr, aurora_get_window(), &sDialogFilter, 1, nullptr, false);
}
void dialog_save(const char*, const char* filterName, const char* pattern, const std::string& defaultName,
                 std::function<void(std::string)> done) {
  if (!dialog_begin(filterName, pattern, std::move(done))) return;
  sDialogDefault = defaultName;
  SDL_ShowSaveFileDialog(dialog_callback, nullptr, aurora_get_window(), &sDialogFilter, 1, sDialogDefault.c_str());
}
void dialog_pump() {
  std::function<void(std::string)> done;
  std::string result;
  {
    std::lock_guard lock{sDialogMutex};
    if (!sDialogBusy || !sDialogReady) return;
    sDialogBusy = sDialogReady = false;
    done = std::move(sDialogDone);
    result = sDialogResult;
  }
  if (done && !result.empty()) done(result);
}

// ---------------------------------------------------------------- test hook
bool gTestOn = false;
Nav gTestNav;
namespace {
std::vector<std::string> sTestQueue;
double sTestNext = 0, sTestPadUntil = 0;
} // namespace
bool test_next(std::string& outCmd) {
  if (!gTestOn) return false;
  const double t = now_sec();
  if (sTestPadUntil > 0 && t >= sTestPadUntil) { sTestPadUntil = 0; fhPcSetPhysPad(0, 0); fhPcSetPhysStick(0, 0); }
  static const bool isolate = [] { const char* e = std::getenv("FOXHOLLOW_PC_TEST_ISOLATE"); const bool on = e && e[0] == '1'; fhPcSetPhysIsolate(on ? 1 : 0); return on; }();
  (void)isolate;
  if (sTestQueue.empty()) {
    const std::string path = gUserDir + "/pc_cmd.txt";
    std::ifstream in(path);
    if (!in) return false;
    std::string line;
    while (std::getline(in, line)) {
      while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
      if (!line.empty()) sTestQueue.push_back(line);
    }
    in.close();
    SDL_RemovePath(path.c_str());
    return false;
  }
  if (t < sTestNext) return false;
  outCmd = sTestQueue.front();
  sTestQueue.erase(sTestQueue.begin());
  sTestNext = t + 0.25;
  unsigned mask = 0;
  int ms = 0;
  if (outCmd.compare(0, 4, "pad ") == 0) {
    std::sscanf(outCmd.c_str() + 4, "%x %d", &mask, &ms);
    fhPcSetPhysPad(mask, 1);
    sTestPadUntil = t + ms / 1000.0;
    sTestNext = sTestPadUntil + 0.15;
    return false;
  }
  if (outCmd.compare(0, 6, "stick ") == 0) {  // stick <x> <y> <ms> [buttons hex]: hold the main stick (needs FOXHOLLOW_PC_TEST_ISOLATE=1)
    int sx = 0, sy = 0;
    std::sscanf(outCmd.c_str() + 6, "%d %d %d %x", &sx, &sy, &ms, &mask);
    fhPcSetPhysStick(sx, sy);
    if (mask) fhPcSetPhysPad(mask, 1);
    sTestPadUntil = t + ms / 1000.0;
    sTestNext = sTestPadUntil + 0.05;
    return false;
  }
  if (outCmd.compare(0, 5, "wait ") == 0) {
    std::sscanf(outCmd.c_str() + 5, "%d", &ms);
    sTestNext = t + ms / 1000.0;
    return false;
  }
  // Navigation words become one frame of injected input.
  if (outCmd == "up") gTestNav.up = true;
  else if (outCmd == "down") gTestNav.down = true;
  else if (outCmd == "left") gTestNav.left = true;
  else if (outCmd == "right") gTestNav.right = true;
  else if (outCmd == "a") gTestNav.accept = true;
  else if (outCmd == "b") gTestNav.back = true;
  else if (outCmd == "x") gTestNav.x = true;
  else if (outCmd == "y") gTestNav.y = true;
  else if (outCmd == "lb") gTestNav.tabPrev = true;
  else if (outCmd == "rb") gTestNav.tabNext = true;
  else return true;
  return false;
}
void test_apply_list(List& list, const std::string& cmd) {
  int n = 0;
  if (cmd.compare(0, 6, "focus ") == 0 && std::sscanf(cmd.c_str() + 6, "%d", &n) == 1) {
    // focus <n> = the n-th row that can be selected
    int seen = -1;
    for (size_t i = 0; i < list.rows.size(); ++i) {
      if (list.rows[i].kind != Row::Choice && list.rows[i].kind != Row::Action) continue;
      if (++seen == n) { list.focus = static_cast<int>(i); break; }
    }
  } else if (cmd.compare(0, 4, "set ") == 0 && std::sscanf(cmd.c_str() + 4, "%d", &n) == 1) {
    // set <n> = choose option n on the focused row
    if (list.focus >= 0 && list.focus < static_cast<int>(list.rows.size())) {
      Row& r = list.rows[list.focus];
      if (r.kind == Row::Choice && !r.locked && n >= 0 && n < static_cast<int>(r.options.size())) {
        r.value = n;
        if (r.set) r.set(n);
      }
    }
  }
}

} // namespace fhpc
#ifdef _WIN32
// ---------------------------------------------------------------- why did it close?
// userdata/pc_log.txt (last run: pc_log_prev.txt): warnings, errors and every way the program can end by itself, with
// the code addresses that led there. Real crashes also leave a Windows dump.
#include <csignal>
#include <windows.h>
extern "C" void fhPcNote(const char* what, int stack) {
  static std::mutex mu;
  static int lines = 0;
  std::lock_guard<std::mutex> lock(mu);
  if (lines > 2000 && !stack) return;
  FILE* f = std::fopen((fhpc::gUserDir + "/pc_log.txt").c_str(), lines == 0 ? "w" : "a");
  if (f == nullptr) return;
  ++lines;
  SYSTEMTIME t;
  GetLocalTime(&t);
  std::fprintf(f, "%02d:%02d:%02d.%03d %.900s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, what ? what : "?");
  if (stack) {
    void* at[40];
    const char* base = reinterpret_cast<const char*>(GetModuleHandleW(nullptr));
    const int n = CaptureStackBackTrace(1, 40, at, nullptr);
    for (int i = 0; i < n; ++i) std::fprintf(f, " %llx", static_cast<unsigned long long>(static_cast<const char*>(at[i]) - base));
    std::fprintf(f, "\n");
  }
  std::fclose(f);
}
extern "C" bool aurora_card_raw_ensure(const char* imagePath);
namespace fhpc { bool gCardReady = true; }
// The memory card exists before the game first looks for it, so a new player never has to make one.
extern "C" void fhPcEnsureCard(void) {
  const char* path = std::getenv("FOXHOLLOW_MEMORY_CARD");
  if (path == nullptr || path[0] == '\0') return;
  const bool had = fhpc::file_exists(path);
  fhpc::gCardReady = aurora_card_raw_ensure(path);
  if (!fhpc::gCardReady) fhPcNote((std::string("memory card could not be made: ") + SDL_GetError()).c_str(), 0);
  else if (!had) fhPcNote("memory card made", 0);
}
static void copy_missing(const std::string& from, const std::string& to) {
  SDL_CreateDirectory(to.c_str());
  int count = 0;
  char** names = SDL_GlobDirectory(from.c_str(), nullptr, 0, &count);  // whole tree, folders before their files
  if (names == nullptr) return;
  for (int i = 0; i < count; ++i) {
    const std::string a = from + "/" + names[i], b = to + "/" + names[i];
    SDL_PathInfo info, there;
    if (!SDL_GetPathInfo(a.c_str(), &info)) continue;
    if (info.type == SDL_PATHTYPE_DIRECTORY) SDL_CreateDirectory(b.c_str());
    else if (!SDL_GetPathInfo(b.c_str(), &there) || there.size != info.size) SDL_CopyFile(a.c_str(), b.c_str());
  }
  SDL_free(names);
}
extern "C" void fhPcCopyMods(const char* from, const char* to) { copy_missing(std::string(from) + "/mods", std::string(to) + "mods"); }
extern "C" void fhPcNoteStart(void) {
  std::remove((fhpc::gUserDir + "/pc_log_prev.txt").c_str());
  std::rename((fhpc::gUserDir + "/pc_log.txt").c_str(), (fhpc::gUserDir + "/pc_log_prev.txt").c_str());
  fhPcNote("started", 0);
  std::atexit([] { fhPcNote("program exit", 1); });
  std::signal(SIGABRT, [](int) { fhPcNote("abort", 1); });
}
#endif
#endif

// The shape of the window (or the whole screen in fullscreen), for the Match Screen aspect ratio.
extern "C" float fhPcWindowAspect(void) {
  int w = 0, h = 0;
  SDL_Window* win = aurora_get_window();
  if (win == nullptr || !SDL_GetWindowSizeInPixels(win, &w, &h) || w <= 0 || h <= 0) return 16.f / 9.f;
  return static_cast<float>(w) / static_cast<float>(h);
}
