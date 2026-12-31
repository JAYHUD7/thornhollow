// Thornhollow PC layer: the in-game menu (same tabs and options as the phone version), photo mode, overlays.
#ifndef __ANDROID__
#include "fhpc.h"

#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

extern "C" void fhAchPhoto(void);  // foxhollow_config.c
extern "C" void fhPcStartChapter(int chapter);
extern "C" void fhPcStartFile(const char* path);
extern "C" void fhPcSetBit(int id, int value);
extern "C" int fhPcGetBit(int id);
extern "C" void fhPcWarp(int idx);
extern "C" void fhPcCaveTp(void);
extern "C" int gFhTestPadTp, gFhTestUseItem, gFhContactHold;
extern "C" void fhPcStartFox(void);
extern "C" long long fhPcResumeTime(void);
extern "C" int fhPcResumeOffered(void);
namespace fhpc {
bool launcher_active();
namespace {
namespace input = aurora::input;

const std::vector<std::string> kNormalInv = {"Normal", "Inverted"};
const char* kRefl = "dev.foxhollow.reflections";
const char* kAim = "com.derneonleon.better-aiming";

List sList;
std::vector<std::string> sTabs;
int sTab = 0;
bool sMenuOpen = false, sDirty = true;
double sMenuAnimFrom = 0;
bool sPhoto = false;
input::LayerId sLayer = input::kInvalidLayerId;

bool better_aim_on() { return mod_enabled(kAim); }

// ---------------------------------------------------------------- 360 camera / C-Menu buttons
const int kDefCam = SDL_GAMEPAD_BUTTON_RIGHT_STICK, kDefCMenu = SDL_GAMEPAD_BUTTON_LEFT_STICK;
bool is_stick_btn(int b) { return b == SDL_GAMEPAD_BUTTON_LEFT_STICK || b == SDL_GAMEPAD_BUTTON_RIGHT_STICK; }
// Buttons the game itself (or the remap) uses can't be given to the 360 camera or the C-Menu.
bool button_in_use(int b) {
  switch (b) {
  case SDL_GAMEPAD_BUTTON_SOUTH: case SDL_GAMEPAD_BUTTON_EAST: case SDL_GAMEPAD_BUTTON_WEST: case SDL_GAMEPAD_BUTTON_NORTH:
  case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: case SDL_GAMEPAD_BUTTON_START:
  case SDL_GAMEPAD_BUTTON_DPAD_UP: case SDL_GAMEPAD_BUTTON_DPAD_DOWN: case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
  case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: case 100: case 101:
    return true;
  default:
    break;
  }
  for (const char* gc : {"A", "B", "X", "Y", "Z", "Start", "L", "R", "Up", "Down", "Left", "Right"})
    if (cfg(std::string("padmap_") + gc, -1) == b) return true;
  return false;
}
std::string cam_btn_label() {
  if (am(2) == 0) return "Off";
  const int b = cfg("cam360_btn", kDefCam);
  if (b < 0) return "Not Set";
  return std::string(pad_button_label(b)) + (is_stick_btn(b) ? " (Double-Tap)" : "");
}
void toggle_360() {
  const int on = am(1) != 0 ? 0 : 1;
  am_set(1, on);
  const int cm = cfg("cmenu_btn", kDefCMenu);
  toast(on ? std::string("360\xC2\xB0 Free Cam: ON  -  ") + (kbm_active() ? kbm_name("CMenu") : std::string(cm >= 0 ? pad_button_label(cm) : "C-Stick")) + " opens the C-Menu"
           : std::string("360\xC2\xB0 Free Cam: OFF"));
}

// ---------------------------------------------------------------- rows
Row am_row(const std::string& label, int slot, std::vector<std::string> opts, bool rebuild = false) {
  return row_choice(label, std::move(opts), am(slot), [slot, rebuild](int v) {
    am_set(slot, v);
    if (slot == 12) FH_NAT(nativeSetKrystalSwap)(nullptr, nullptr, v);
    if (rebuild) sDirty = true;
  });
}
void preset_custom() {
  if (cfg("gfx_preset", 0) != 0) { cfg_set("gfx_preset", 0); sDirty = true; }
}

void build_graphics() {
  auto& rows = sList.rows;
  char autoLabel[48];
  std::snprintf(autoLabel, sizeof(autoLabel), "Auto (%.2fx)", auto_scale());
  rows.push_back(row_header("PERFORMANCE"));
  {
    Row r = row_cfg("Performance Preset", "gfx_preset", 0, {"Custom", "Performance", "Balanced", "Max Quality", "Ultra (Supersampled)"}, [](int v) {
      if (v != 0) {
        // {resolution index, FSR mode, anisotropic index, supersampling index}
        static const int preset[5][4] = {{0, 0, 0, 0}, {3, 4, 2, 0}, {0, 2, 1, 0}, {0, 0, 0, 0}, {0, 0, 0, 2}};
        cfg_set("scale", preset[v][0]);
        cfg_set("upscaler", 0);
        cfg_set("fsr_mode", preset[v][1]);
        cfg_set("aniso", preset[v][2]);
        cfg_set("ssaa", preset[v][3]);
        if (v == 4) { cfg_set("draw_dist", 2); cfg_set("shadow_hq", 1); }
        apply_enhance();
        apply_scale();
        FH_NAT(nativeSetAniso)(nullptr, nullptr, kAniso[clampi(preset[v][2], 0, 4)]);
      }
      sDirty = true;
    });
    r.full = true;
    rows.push_back(r);
  }
  rows.push_back(row_note("PERFORMANCE = 2x + SIMPLE UPSCALING  \xC2\xB7  BALANCED = AUTO + SIMPLE UPSCALING  \xC2\xB7  MAX = AUTO  "
                          "\xC2\xB7  ULTRA = AUTO + 2x SUPERSAMPLING"));
  rows.push_back(row_header("DISPLAY"));
  rows.push_back(row_cfg("Resolution Scale", "scale", 0,
                         {autoLabel, "1.0x (480p)", "1.5x (720p)", "2.0x (960p)", "2.5x (1200p)", "3.0x (1440p)",
                          "4.0x (1920p)", "5.0x (2400p)", "6.0x (2880p)", "8.0x (3840p)"},
                         [](int) { apply_scale(); preset_custom(); }));
  rows.push_back(row_cfg("Supersampling", "ssaa", 0, {"Off", "1.5x", "2x", "3x"}, [](int) { apply_scale(); preset_custom(); }));
  rows.push_back(row_cfg("Draw Distance", "draw_dist", 0, {"Original", "1.5x", "2x", "3x"}, [](int) { apply_enhance(); preset_custom(); }));
  rows.push_back(row_cfg("Shadow Quality", "shadow_hq", 0, {"Original", "High"}, [](int) { apply_enhance(); preset_custom(); }));
  rows.push_back(row_cfg("Frame Rate", "fps_rate", fps_default(), fps_options(), [](int) { apply_fps(); }));
  rows.push_back(row_cfg("Aspect Ratio", "aspect", 0, {"16:9", "20:9", "4:3", "21:9 Ultrawide", "32:9 Super Ultrawide", "Match Screen"},
                         [](int v) { FH_NAT(nativeSetScreenStyle)(nullptr, nullptr, v); }));
  rows.push_back(row_cfg("Ultrawide HUD Position", "hud_spread", 0, {"Screen Edges", "Near the Edges", "Halfway", "Near the Middle", "Middle (16:9)"}, [](int) { apply_hud_spread(); }));
  rows.push_back(row_cfg("Fullscreen (F11)", "fullscreen", 1, kOffOn, [](int) { apply_fullscreen(); }));
  rows.push_back(row_cfg("V-Sync", "vsync", 1, kOffOn, [](int v) { aurora_enable_vsync(v != 0); }));
  rows_hdr(rows);
  rows.push_back(row_upscaler([] { apply_scale(); preset_custom(); sDirty = true; }));
  rows.push_back(row_upscale_quality([] { apply_scale(); preset_custom(); }));
  rows.push_back(row_cfg("Simple Upscaling", "fsr_mode", 0, {"Off", "Ultra Quality", "Quality", "Balanced", "Performance"},
                         [](int) { apply_scale(); preset_custom(); }));
  rows.push_back(row_cfg("Simple Upscaling Sharpness", "fsr_sharp", 1, {"Lite (Fast)", "Edge-Adaptive"}, [](int) { apply_scale(); }));
  rows.push_back(row_cfg("Anisotropic Filtering", "aniso", 0, {"16x", "8x", "4x", "2x", "1x"}, [](int v) {
    FH_NAT(nativeSetAniso)(nullptr, nullptr, kAniso[clampi(v, 0, 4)]);
    preset_custom();
  }));
  rows.push_back(row_note("NVIDIA DLSS \xC2\xA9 NVIDIA Corporation  \xC2\xB7  AMD FIDELITYFX SUPER RESOLUTION \xC2\xA9 ADVANCED MICRO DEVICES, INC."));
  rows.push_back(row_header("ENHANCEMENTS"));
  if (mod_present("com.marcelus.hd-textures"))
    rows.push_back(row_cfg("HD Textures", "hd_tex", 1, kOffOn, [](int v) { FH_NAT(nativeSetHdTextures)(nullptr, nullptr, v); }));
  if (mod_present("zz.custom-textures"))
    rows.push_back(row_cfg("Custom Texture Pack", "custom_tex", 1, kOffOn,
                           [](int v) { FH_NAT(nativeSetCustomTextures)(nullptr, nullptr, v); }));
  if (mod_present(kRefl)) {
    const std::vector<std::string> strengths = {"Recommended", "Off", "10%", "20%", "30%", "40%", "50%", "60%",
                                                "70%",         "80%", "90%", "100%"};
    rows.push_back(row_cfg("Water Reflections", "refl_on", 1, kOffOn, [](int v) { modcfg_set(kRefl, "enabled", v == 1); }));
    rows.push_back(row_cfg("Reflection Quality", "refl_q", 2, {"Low", "Medium", "High"}, [](int v) {
      static const char* q[] = {"low", "medium", "high"};
      modcfg_set(kRefl, "quality", q[clampi(v, 0, 2)]);
    }));
    rows.push_back(row_cfg("Floor Reflections", "refl_floor", 0, strengths,
                           [](int v) { modcfg_set(kRefl, "floorStrength", refl_strength(0, v)); }));
    rows.push_back(row_cfg("Water Reflection Strength", "refl_water", 0, strengths,
                           [](int v) { modcfg_set(kRefl, "waterStrength", refl_strength(1, v)); }));
    rows.push_back(row_cfg("Ice Reflections", "refl_ice", 0, strengths,
                           [](int v) { modcfg_set(kRefl, "iceStrength", refl_strength(2, v)); }));
  }
  rows.push_back(row_header("OVERLAY"));
  rows.push_back(row_cfg("FPS Counter", "show_fps", 0, kOffOn));
  rows.push_back(row_cfg("Frame Time", "show_ft", 0, kOffOn));
  rows.push_back(row_cfg("GPU Load & Clock", "show_gpu", 0, kOffOn));
  rows.push_back(row_cfg("CPU Load", "show_cpu", 0, kOffOn));
  rows.push_back(row_cfg("Temperature", "show_temp", 0, kOffOn));
  rows.push_back(row_cfg("RAM Usage", "show_ram", 0, kOffOn));
  rows.push_back(row_cfg("Battery", "show_bat", 0, kOffOn));
  rows.push_back(row_cfg("Position", "stat_pos", 0, {"Top-Left", "Top-Right", "Bottom-Left", "Bottom-Right"}));
  rows.push_back(row_cfg("Size", "stat_size", 1, {"Compact", "Medium", "Large"}));
}

void build_filters() {
  auto& rows = sList.rows;
  const int f1 = clampi(cfg("screen_filter", 0), 0, 20);
  int f2 = clampi(cfg("screen_filter2", 0), 0, 20);
  if (f1 != 0 && f1 == f2) { f2 = 0; cfg_set("screen_filter2", 0); apply_filters(); }
  std::vector<std::string> pcts;
  for (int p = 5; p <= 100; p += 5) pcts.push_back(std::to_string(p) + "%");
  auto slot_row = [&](const char* label, const char* key, int cur, int other) {
    // The list leaves out the filter the other slot holds, so ids are mapped through `ids`.
    std::vector<int> ids;
    std::vector<std::string> names;
    int index = 0;
    for (int id = 0; id < kFilterCount; ++id) {
      if (id != 0 && id == other) continue;
      if (id == cur) index = static_cast<int>(ids.size());
      ids.push_back(id);
      names.push_back(kFilterNames[id]);
    }
    const std::string k = key;
    rows.push_back(row_choice(label, names, index, [ids, k](int v) {
      cfg_set(k, ids[clampi(v, 0, static_cast<int>(ids.size()) - 1)]);
      apply_filters();
      sDirty = true;
    }));
  };
  rows.push_back(row_note("Changes apply instantly. Mix any two filters, each at its own strength."));
  rows.push_back(row_header("FILTER 1"));
  slot_row("Filter 1", "screen_filter", f1, f2);
  rows.push_back(row_choice("Filter 1 Strength", pcts, clampi(cfg("filter_pct", 70) / 5, 1, 20) - 1,
                            [](int v) { cfg_set("filter_pct", (v + 1) * 5); apply_filters(); }));
  rows.push_back(row_header("FILTER 2  \xC2\xB7  APPLIED ON TOP OF FILTER 1"));
  slot_row("Filter 2", "screen_filter2", f2, f1);
  rows.push_back(row_choice("Filter 2 Strength", pcts, clampi(cfg("filter2_pct", 70) / 5, 1, 20) - 1,
                            [](int v) { cfg_set("filter2_pct", (v + 1) * 5); apply_filters(); }));
  rows.push_back(row_note("Order matters: Filter 2 works on Filter 1's picture. Try Toon + CRT, Clarity + Cinematic, "
                          "Pixel + Handheld, Glow + VHS."));
  rows.push_back(row_note("Photo mode cycles Filter 1 and keeps Filter 2."));
}

void build_camera() {
  auto& rows = sList.rows;
  rows.push_back(am_row("Field of View", 4, {"Default", "+10", "+15", "+20", "+25", "Closest", "Closer"}));
  rows.push_back(am_row("Arwing Field of View", 41, {"Default", "+5", "+10", "+15", "+20", "+25", "+30"}));
  rows.push_back(am_row("Camera Y-Axis", 5, kNormalInv));
  rows.push_back(am_row("Camera X-Axis", 6, kNormalInv));
  rows.push_back(am_row("360\xC2\xB0 Cam Sensitivity", 39, {"Default", "0.5x", "0.75x", "1.25x", "1.5x", "2x", "2.5x", "3x"}));
}
void build_character() {
  auto& rows = sList.rows;
  rows.push_back(am_row("Playable Character", 12, {"Fox", "Krystal"}));
  rows.push_back(am_row("Krystal in Talking Cutscenes", 31, {"Switch to Fox", "Keep Krystal"}));
  rows.push_back(am_row("Full Cutscene Fur", 0, {"Off (Vanilla)", "On (Always Full)"}));
}
void build_controls() {
  auto& rows = sList.rows;
  rows.push_back(row_header("MOUSE AND KEYBOARD"));
  rows.push_back(row_cfg("Mouse Look", "mouse_look", 1, kOffOn));
  rows.push_back(row_cfg("Mouse Speed", "mouse_sens", 5, kbm_sens_options()));
  rows.push_back(row_cfg("Mouse Aim Speed", "mouse_aim_sens", 5, kbm_sens_options()));
  rows.push_back(row_cfg("Mouse Y-Axis", "mouse_inv_y", 0, kNormalInv));
  rows.push_back(row_cfg("Mouse X-Axis", "mouse_inv_x", 0, kNormalInv));
  rows.push_back(row_cfg("Arwing Up / Down (Mouse, Keys)", "mouse_fly_inv", 0, kNormalInv));
  rows.push_back(row_cfg("Key Names on Buttons", "key_prompts", 1, kOffOn));
  rows.push_back(row_header("KEYS  \xC2\xB7  A KEY CAN ONLY BE IN ONE PLACE"));
  for (int i = 0; i < kKeyBindCount; ++i) {
    Row r = row_action(kKeyBinds[i].label, kbm_code_name(kbm_code(i)), [i](int) { kbm_rebind(i, [] { sDirty = true; }); });
    r.hint = kKeyBinds[i].hint;
    rows.push_back(r);
  }
  rows.push_back(row_header("VIBRATION"));
  rows.push_back(row_cfg("Vibration Strength", "rumble_lvl", 3, {"Off", "Low", "Medium", "Full"},
                         [](int v) { FH_NAT(nativeSetRumble)(nullptr, nullptr, kRumble[clampi(v, 0, 3)]); }));
  rows.push_back(row_cfg("Hold-A Auto-Mash", "hold_a", 0, kOffOn, [](int) { apply_env(false); }));
  rows.push_back(row_header("GYRO AIMING  \xC2\xB7  TAP L TO RE-CENTER, HOLD L TO PAUSE"));
  rows.push_back(row_cfg("Gyro Aiming", "gyro_on", 0, kOffOn));
  rows.push_back(row_cfg("Gyro Sensitivity", "gyro_sens", 1, {"Low", "Medium", "High", "Very High"}));
  rows.push_back(row_cfg("Gyro Invert Y", "gyro_inv_y", 0, kOffOn));
  rows.push_back(row_cfg("Gyro Invert X", "gyro_inv_x", 0, kOffOn));
  rows.push_back(row_note("Gyro aiming needs a controller with a motion sensor (DualSense, DualShock 4, Switch Pro)."));
  if (!extra_options()) return;
  rows.push_back(row_header("360\xC2\xB0 FREE CAMERA"));
  rows.push_back(row_action("360\xC2\xB0 Cam Button", cam_btn_label(), [](int) {
    capture_open("360\xC2\xB0 CAM BUTTON", false, "Default (R3, Double-Tap)", "Off", [](int result, int code) {
      if (result == 1) {
        if (button_in_use(code)) { toast("The game uses that button. Pick L3, R3, Back/Select or a paddle."); return; }
        if (code == cfg("cmenu_btn", kDefCMenu)) { toast("That button already opens the C-Menu"); return; }
        cfg_set("cam360_btn", code);
        am_set(2, 1);
      } else if (result == 2) {
        cfg_set("cam360_btn", kDefCam);
        if (cfg("cmenu_btn", kDefCMenu) == kDefCam) cfg_set("cmenu_btn", kDefCMenu);
        am_set(2, 1);
      } else if (result == 3) {
        am_set(2, 0);
        if (am(1) != 0) am_set(1, 0);
      }
      sDirty = true;
    });
  }));
  {
    const int cm = cfg("cmenu_btn", kDefCMenu);
    Row r = row_action("C-Menu Button (360\xC2\xB0)", cm < 0 ? "Not Set" : pad_button_label(cm), [](int) {
      capture_open("C-MENU BUTTON", false, "Default (L3)", "", [](int result, int code) {
        if (result == 1) {
          if (button_in_use(code)) { toast("The game uses that button. Pick L3, R3, Back/Select or a paddle."); return; }
          if (am(2) != 0 && code == cfg("cam360_btn", kDefCam)) { toast("That button already toggles the 360\xC2\xB0 camera"); return; }
          cfg_set("cmenu_btn", code);
        } else if (result == 2) {
          cfg_set("cmenu_btn", kDefCMenu);
          if (cfg("cam360_btn", kDefCam) == kDefCMenu) cfg_set("cam360_btn", kDefCam);
        }
        sDirty = true;
      });
    });
    rows.push_back(r);
  }
  rows.push_back(row_note("With Mouse Look on, the mouse always moves the camera. Keys are on the Controls page."));
  rows.push_back(am_row("Free Cam Recenter", 3, {"L Trigger", "Z Toggle", "D-Pad Up", "D-Pad Down", "R Trigger"}));
  rows.push_back(row_header("OTHER"));
  rows.push_back(am_row("Staff Aim Y-Axis", 7, kNormalInv));
  rows.push_back(am_row("Arwing Y-Axis", 8, kNormalInv));
  rows.push_back(am_row("Bottom-Left Radar", 11, {"Show", "Hidden"}));
}
void lock_rows(size_t from) {
  for (size_t i = from; i < sList.rows.size(); ++i)
    if (sList.rows[i].kind == Row::Choice) {
      sList.rows[i].locked = true;
      sList.rows[i].valueText = "Locked";
      sList.rows[i].lockMsg = "Turn off Hard Mode to use this";
    }
}
void build_cheats() {
  auto& rows = sList.rows;
  const bool hard = am(21) != 0;
  if (hard) rows.push_back(row_note("CHEATS ARE OFF WHILE HARD MODE IS ON  \xC2\xB7  TURN HARD MODE OFF TO USE THEM", true));
  const size_t from = rows.size();
  rows.push_back(am_row("Infinite Health", 13, kOffOn));
  rows.push_back(am_row("Arwing Invincibility", 35, kOffOn));
  rows.push_back(am_row("Infinite Magic", 14, kOffOn));
  rows.push_back(am_row("Max Resources", 28, kOffOn));
  rows.push_back(am_row("Max Fuel Cells", 37, kOffOn));
  rows.push_back(am_row("Never Feed Tricky", 16, kOffOn));
  rows.push_back(am_row("Speed Boost", 17, {"Off", "1.25x", "1.5x", "2x", "2.5x", "3x"}));
  rows.push_back(am_row("Moon Jump", 18, {"Off", "Hold Z", "Hold D-Pad Up", "Hold Y", "Hold LB"}));
  rows.push_back(am_row("Climb Speed (Ladders/Walls)", 29, {"Normal", "2x", "4x"}));
  rows.push_back(am_row("Perfect Fear Test", 33, kOffOn));
  rows.push_back(am_row("Easy Flame Challenge", 34, kOffOn));
  rows.push_back(am_row("Easy OFP Electric Floor", 36, kOffOn));
  if (hard) lock_rows(from);
}
void build_mods() {
  auto& rows = sList.rows;
  const bool hard = am(21) != 0;
  if (hard) rows.push_back(row_note("HARD MODE PLAYS VANILLA  \xC2\xB7  HELPER MODS AND CHEATS ARE OFF", true));
  rows.push_back(am_row("Hard Mode (Damage Taken)", 21, {"Off", "2x", "3x"}, true));
  rows.push_back(am_row("Heat Waves", 40, {"On (Original)", "Off"}));
  const size_t from = rows.size();
  rows.push_back(am_row("One-Hit Kills", 22, kOffOn));
  rows.push_back(am_row("Enemy Respawn Delay", 30, {"Normal", "2x Longer", "4x Longer", "Never"}));
  rows.push_back(am_row("Easier Overhead Hits", 32, kOffOn));
  if (hard) lock_rows(from);
  const int st = FH_NAT(nativeUnlockAllState)(nullptr, nullptr);
  const std::string text = st == 1 ? "On \xC2\xB7 This Save" : (hard ? "Locked" : (st < 0 ? "No Save" : "Off"));
  rows.push_back(row_action("Unlock All Abilities", text, [st, hard](int) {
    if (st == 1) { toast("Unlocked on this save file. Erase the save to remove it."); return; }
    if (hard) { toast("Turn off Hard Mode to use helper mods"); return; }
    if (st < 0) { toast("Load a save file first"); return; }
    confirm_open("WARNING",
                 "Unlock All Abilities permanently adds every spell, item and upgrade to this save.\n\nIt is tied to the "
                 "save file you have loaded. The only way to remove it is to erase that save.",
                 "Unlock Everything", true, [] {
                   if (FH_NAT(nativeUnlockAllMark)(nullptr, nullptr) != 1) toast("Load a save file first");
                   else toast("Everything is unlocked on this save");
                   sDirty = true;
                 });
  }));
  if (st != 1)
    rows.push_back(row_note("Unlock All is tied to the save file you have loaded. The only way to remove it is to erase that save."));
}
void build_trophies() {
  auto& rows = sList.rows;
  static const int cheats[] = {13, 14, 16, 17, 18, 22, 28, 33, 34, 35, 36, 37};
  bool paused = FH_NAT(nativeUnlockAllState)(nullptr, nullptr) == 1;
  for (int c : cheats) paused = paused || (am(21) == 0 && am(c) != 0);
  trophy_rows(rows, paused);
}

// Quick save state machine
int sQsWaiting = 0;  // 1 save, 2 load
double sQsKeyAt = 0;  // the keys wait until then: no second load on top of one that is still running
double sQsDeadline = 0, sQsMsgUntil = 0, sQsLoadArmedUntil = 0;
std::string sQsSaveMsg, sQsLoadMsg;
std::string qs_when(long long t) {
  if (t <= 0) return "EMPTY";
  const long long d = static_cast<long long>(std::time(nullptr)) - t;
  if (d < 60) return "SAVED JUST NOW";
  const std::time_t tt = static_cast<std::time_t>(t);
  char clock[32] = "";
  if (const std::tm* tm = std::localtime(&tt)) std::strftime(clock, sizeof(clock), d < 86400 ? "%I:%M %p" : "%b %d, %I:%M %p", tm);
  if (d < 3600) return "SAVED " + std::to_string(d / 60) + " MIN AGO (" + clock + ")";
  return std::string("SAVED ") + clock;
}
void build_quicksave() {
  auto& rows = sList.rows;
  rows.push_back(row_header("QUICK SAVE  \xC2\xB7  SAVE ANYWHERE, LOAD BACK INSTANTLY"));
  rows.push_back(row_note("Your memory card save is not touched."));
  const long long t = FH_NAT(nativeQuickSaveTime)(nullptr, nullptr);
  if (t < 0) {
    rows.push_back(row_note("Load a save file first - quick saves belong to the save file you're playing."));
    return;
  }
  const bool msg = now_sec() < sQsMsgUntil;
  Row save = row_action("Quick Save", msg && !sQsSaveMsg.empty() ? sQsSaveMsg : "SAVE HERE", [](int) {
    if (sQsWaiting) return;
    FH_NAT(nativeQuickRequest)(nullptr, nullptr, 1);
    sQsWaiting = 1;
    sQsDeadline = now_sec() + 1.5;
  });
  save.full = true;
  rows.push_back(save);
  if (const long long last = fhPcResumeTime(); last > 0) {
    static double armedUntil = 0;
    Row back = row_action("Back To Last Spot", now_sec() < armedUntil ? "PRESS AGAIN TO GO BACK" : qs_when(last), [](int) {
      if (sQsWaiting) return;
      if (now_sec() >= armedUntil) { armedUntil = now_sec() + 3.0; sDirty = true; return; }
      armedUntil = 0;
      FH_NAT(nativeQuickRequest)(nullptr, nullptr, 3);
      sQsWaiting = 3;
      sQsDeadline = now_sec() + 1.5;
    });
    back.full = true;
    rows.push_back(back);
  }
  std::string loadText = msg && !sQsLoadMsg.empty() ? sQsLoadMsg : qs_when(t);
  if (now_sec() < sQsLoadArmedUntil) loadText = "PRESS AGAIN TO LOAD - UNSAVED PROGRESS IS LOST";
  Row load = row_action("Quick Load", loadText, [t](int) {
    if (sQsWaiting) return;
    if (t <= 0) { sQsLoadMsg = "NOTHING SAVED YET"; sQsSaveMsg.clear(); sQsMsgUntil = now_sec() + 2.0; sDirty = true; return; }
    if (now_sec() >= sQsLoadArmedUntil) { sQsLoadArmedUntil = now_sec() + 3.0; sDirty = true; return; }
    sQsLoadArmedUntil = 0;
    FH_NAT(nativeQuickRequest)(nullptr, nullptr, 2);
    sQsWaiting = 2;
    sQsDeadline = now_sec() + 1.5;
  });
  load.full = true;
  load.warn = now_sec() < sQsLoadArmedUntil;
  rows.push_back(load);
  rows.push_back(row_note("Your last spot is saved by itself every few seconds and when you close the game."));
  rows.push_back(row_note("Each save file has its own quick save. Quick saving works when you're on foot "
                          "(not swimming, climbing or in a cutscene)."));
}
void quicksave_tick() {
  static double lastRefresh = 0;
  if (sMenuOpen && sTab < static_cast<int>(sTabs.size()) && sTabs[sTab] == "QUICK SAVE" && now_sec() - lastRefresh > 0.5) {
    lastRefresh = now_sec();
    sDirty = true;
  }
  if (fhPcResumeOffered()) toast("Want to continue where you left off? Menu > Quick Save > Back To Last Spot", 12.0);
  if (!sQsWaiting) return;
  const int r = FH_NAT(nativeQuickResult)(nullptr, nullptr);
  if (r == 0 && now_sec() < sQsDeadline) return;
  if (sQsWaiting == 1) {
    sQsSaveMsg = r == 1 ? "SAVED" : (r == -1 ? "CAN'T SAVE HERE - STAND ON SOLID GROUND" : "SAVE FAILED");
    sQsLoadMsg.clear();
    toast(r == 1 ? "Game Saved" : r == -2 ? "Quick save failed: the file could not be written"
                                          : "Can't save here. Stand on solid ground, outside a cutscene.");
  } else {
    if (r == 1) sQsKeyAt = now_sec() + 4.0;
    else if (!sMenuOpen) toast(r == -2 ? "The quick save is damaged" : "Can't load right now");
    if (r == 1) { sMenuOpen = false; toast(sQsWaiting == 3 ? "Back at your last spot" : "Quick save loaded"); }
    sQsLoadMsg = r == 1 ? "LOADED" : (r == -1 ? "CAN'T LOAD RIGHT NOW" : "QUICK SAVE IS DAMAGED");
    sQsSaveMsg.clear();
  }
  sQsMsgUntil = now_sec() + 2.5;
  sQsWaiting = 0;
  sDirty = true;
}

// The quick save and quick load keys, while playing.
void quicksave_keys() {
  const bool save = bind_hit("QuickSave"), load = bind_hit("QuickLoad");
  if ((!save && !load) || sQsWaiting || now_sec() < sQsKeyAt) return;
  const long long t = FH_NAT(nativeQuickSaveTime)(nullptr, nullptr);
  if (t < 0) { toast("Load a save file first"); return; }
  if (!save && t == 0) { toast("No quick save yet. " + kbm_name("QuickSave") + " makes one."); return; }
  sQsWaiting = save ? 1 : 2;
  FH_NAT(nativeQuickRequest)(nullptr, nullptr, sQsWaiting);
  sQsDeadline = now_sec() + 1.5;
}

// Better Aiming rows (values live in mod_config.json, the mod re-reads them live)
Row aim_flag(const char* label, const char* key, bool def) {
  const std::string k = key;
  const json j = modcfg_get(kAim, key, def);
  return row_choice(label, kOffOn, (j.is_boolean() ? j.get<bool>() : def) ? 1 : 0,
                    [k](int v) { modcfg_set(kAim, k.c_str(), v == 1); });
}
Row aim_pick(const char* label, const char* key, std::vector<std::string> ids, std::vector<std::string> names, const char* def) {
  const json j = modcfg_get(kAim, key, def);
  const std::string cur = j.is_string() ? j.get<std::string>() : def;
  int index = 0;
  for (size_t i = 0; i < ids.size(); ++i) if (ids[i] == cur) index = static_cast<int>(i);
  const std::string k = key;
  return row_choice(label, std::move(names), index,
                    [k, ids](int v) { modcfg_set(kAim, k.c_str(), ids[clampi(v, 0, static_cast<int>(ids.size()) - 1)]); });
}
Row aim_num(const char* label, const char* key, std::vector<double> values, const char* suffix, double def) {
  const json j = modcfg_get(kAim, key, def);
  const double cur = j.is_number() ? j.get<double>() : def;
  int index = 0;
  std::vector<std::string> names;
  for (size_t i = 0; i < values.size(); ++i) {
    if (std::fabs(values[i] - cur) < std::fabs(values[index] - cur)) index = static_cast<int>(i);
    char b[32];
    std::snprintf(b, sizeof(b), "%g%s", values[i], suffix);
    names.push_back(b);
  }
  const std::string k = key;
  return row_choice(label, std::move(names), index,
                    [k, values](int v) { modcfg_set(kAim, k.c_str(), values[clampi(v, 0, static_cast<int>(values.size()) - 1)]); });
}
void build_aiming() {
  auto& rows = sList.rows;
  const std::vector<double> speed = {0.1, 0.25, 0.5, 0.75, 1, 1.25, 1.5, 2, 2.5, 3, 4, 5};
  const std::vector<std::string> aimIds = {"original", "free", "centered"}, aimNames = {"Original", "Free", "Centered"};
  rows.push_back(row_header("STAFF"));
  rows.push_back(aim_pick("Fire Blaster Aim", "fireAimMode", aimIds, aimNames, "free"));
  rows.push_back(aim_pick("Freeze Blast Aim", "freezeAimMode", aimIds, aimNames, "original"));
  rows.push_back(aim_flag("Freeze Blast Crosshair", "freezeBlastCrosshair", false));
  rows.push_back(aim_flag("Direct Spell Switching", "directSpellSwitching", true));
  rows.push_back(aim_flag("Aim While Moving (C-Stick)", "aimWhileMoving", false));
  rows.push_back(aim_flag("Blaster HUD Fix", "blasterHudFix", true));
  rows.push_back(aim_num("Aim Speed", "aimSpeed", speed, "x", 1));
  rows.push_back(aim_num("Aim Vertical Range", "aimVerticalRangeDegrees", {0, 45, 60, 90, 103, 120, 135, 150, 165, 180}, "\xC2\xB0", 135));
  rows.push_back(aim_flag("Invert Aim X", "invertAimX", false));
  rows.push_back(aim_flag("Invert Aim Y", "invertAimY", true));
  rows.push_back(row_header("BINOCULARS"));
  rows.push_back(aim_pick("Binocular Controls", "binocularMode", {"original", "modern"}, {"Original", "Modern"}, "modern"));
  rows.push_back(aim_num("Binocular Speed", "binocularSpeed", speed, "x", 1));
  rows.push_back(aim_num("Binocular Inertia", "binocularInertia", {0, 0.25, 0.5, 0.75, 1, 1.5, 2, 3, 5, 7.5, 10}, "", 1));
  rows.push_back(aim_num("Binocular Vertical Range", "binocularVerticalRangeDegrees", {0, 30, 60, 90, 120, 150, 180}, "\xC2\xB0", 180));
  rows.push_back(aim_flag("Invert Binocular X", "invertBinocularX", false));
  rows.push_back(aim_flag("Invert Binocular Y", "invertBinocularY", true));
  rows.push_back(row_header("FLIGHT"));
  rows.push_back(aim_num("Flight Sensitivity", "flightSensitivity", {0.1, 0.25, 0.5, 0.75, 1, 1.25, 1.5, 1.75, 2}, "x", 1));
  rows.push_back(aim_flag("Invert Flight X", "invertFlightX", false));
  rows.push_back(aim_flag("Invert Flight Y", "invertFlightY", false));
}

void build_audio() {
  auto& rows = sList.rows;
  auto vol = [](const char* label, const char* key) {
    return row_cfg(label, key, 10, {"Off", "10%", "20%", "30%", "40%", "50%", "60%", "70%", "80%", "90%", "100%"},
                   [](int) { apply_audio(); });
  };
  rows.push_back(row_header("VOLUME"));
  rows.push_back(vol("Master Volume", "vol_master"));
  rows.push_back(vol("Music", "vol_music"));
  rows.push_back(vol("Voices & Cutscenes", "vol_voice"));
  rows.push_back(vol("All Sound Effects", "vol_sfx"));
  rows.push_back(row_header("SOUND EFFECTS"));
  rows.push_back(vol("Fox, Staff & Arwing", "vol_player"));
  rows.push_back(vol("Tricky", "vol_tricky"));
  rows.push_back(vol("Enemies", "vol_enemy"));
  rows.push_back(vol("World & Ambience", "vol_world"));
  rows.push_back(vol("Menus & Pickups", "vol_menu"));
  rows.push_back(row_action("Reset Volumes", "All 100%", [](int) {
    for (const char* k : {"vol_master", "vol_music", "vol_voice", "vol_sfx", "vol_player", "vol_tricky", "vol_enemy", "vol_world", "vol_menu"})
      cfg_set(k, 10);
    apply_audio();
    sDirty = true;
  }));
}

void rebuild() {
  sDirty = false;
  if (extra_options())
    sTabs = {"GRAPHICS", "AUDIO", "FILTERS", "CAMERA", "CHARACTER", "CONTROLS", "CHEATS", "MODS", "TROPHIES", "QUICK SAVE"};
  else sTabs = {"GRAPHICS", "AUDIO", "FILTERS", "CONTROLS", "QUICK SAVE"};
  if (better_aim_on()) sTabs.push_back("AIMING");
  sTab = clampi(sTab, 0, static_cast<int>(sTabs.size()) - 1);
  sList.rows.clear();
  const std::string& t = sTabs[sTab];
  sList.twoColumns = !(t == "FILTERS" || t == "QUICK SAVE");
  if (t == "GRAPHICS") build_graphics();
  else if (t == "AUDIO") build_audio();
  else if (t == "FILTERS") build_filters();
  else if (t == "CAMERA") build_camera();
  else if (t == "CHARACTER") build_character();
  else if (t == "CONTROLS") build_controls();
  else if (t == "CHEATS") build_cheats();
  else if (t == "MODS") build_mods();
  else if (t == "TROPHIES") build_trophies();
  else if (t == "QUICK SAVE") build_quicksave();
  else if (t == "AIMING") build_aiming();
  sList.fix_focus();
}
void set_tab(int tab) {
  const int n = static_cast<int>(sTabs.size());
  if (n == 0) return;
  sTab = ((tab % n) + n) % n;
  sList.reset();
  sDirty = true;
}
void open_menu() {
  if (sMenuOpen) return;
  sMenuOpen = true;
  sMenuAnimFrom = now_sec();
  sList.reset();
  sDirty = true;
}
void reset_mods() {
  confirm_open("RESET EXTRA OPTIONS", "Camera, character, controls, cheats and mods go back to their defaults.", "Reset", false, [] {
    for (int k = 0; k < 42; ++k) cfg_set("am_" + std::to_string(k), k == 2 ? 1 : 0);
    am_write();
    FH_NAT(nativeSetKrystalSwap)(nullptr, nullptr, 0);
    toast("Camera, character, controls, cheats and mods reset");
    sDirty = true;
  });
}

// ---------------------------------------------------------------- photo mode
void fh_png_chunk(FILE* f, const char* type, const uint8_t* data, uint32_t len) {
  const uint8_t head[8] = {uint8_t(len >> 24), uint8_t(len >> 16), uint8_t(len >> 8), uint8_t(len),
                           uint8_t(type[0]),   uint8_t(type[1]),   uint8_t(type[2]),  uint8_t(type[3])};
  fwrite(head, 1, 8, f);
  if (len) fwrite(data, 1, len, f);
  uLong crc = crc32(0L, head + 4, 4);
  if (len) crc = crc32(crc, data, len);
  const uint8_t tail[4] = {uint8_t(crc >> 24), uint8_t(crc >> 16), uint8_t(crc >> 8), uint8_t(crc)};
  fwrite(tail, 1, 4, f);
}
// Writes the captured frame as a PNG (called by aurora on the render thread).
int fh_write_png(const char* path, const unsigned char* px, unsigned w, unsigned h, unsigned stride, int bgra) {
  std::vector<uint8_t> raw(static_cast<size_t>(h) * (1 + w * 3));
  for (uint32_t y = 0; y < h; ++y) {
    uint8_t* row = raw.data() + static_cast<size_t>(y) * (1 + w * 3);
    const uint8_t* src = px + static_cast<size_t>(y) * stride;
    *row++ = 0;
    for (uint32_t x = 0; x < w; ++x, src += 4, row += 3) {
      row[0] = bgra ? src[2] : src[0];
      row[1] = src[1];
      row[2] = bgra ? src[0] : src[2];
    }
  }
  uLongf zlen = compressBound(static_cast<uLong>(raw.size()));
  std::vector<uint8_t> z(zlen);
  if (compress2(z.data(), &zlen, raw.data(), static_cast<uLong>(raw.size()), 6) != Z_OK) return 0;
  FILE* f = fopen(path, "wb");
  if (!f) return 0;
  static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  fwrite(sig, 1, 8, f);
  const uint8_t ihdr[13] = {uint8_t(w >> 24), uint8_t(w >> 16), uint8_t(w >> 8), uint8_t(w), uint8_t(h >> 24),
                            uint8_t(h >> 16), uint8_t(h >> 8),  uint8_t(h),      8,          2,
                            0,                0,                0};
  fh_png_chunk(f, "IHDR", ihdr, 13);
  fh_png_chunk(f, "IDAT", z.data(), static_cast<uint32_t>(zlen));
  fh_png_chunk(f, "IEND", nullptr, 0);
  const bool ok = ferror(f) == 0;
  fclose(f);
  return ok ? 1 : 0;
}
int sPhotoFilter = 0;
bool sPhotoHideUi = false, sPhotoWaiting = false;
double sPhotoWaitUntil = 0, sPhotoFlashAt = -10, sPhotoNoteUntil = 0;
std::string sPhotoNote;
int sPhotoCapture = 0;  // 1 = requested, waiting for the file
bool sPhotoOverButtons = false;
float sPhotoZoomHeld = 0, sPhotoTiltHeld = 0;  // from the on-screen buttons

float dead(float v) {
  const float a = std::fabs(v);
  if (a < 0.16f) return 0.f;
  const float o = (a - 0.16f) / 0.84f;
  return (v < 0 ? -1.f : 1.f) * (0.6f * o * o + 0.4f * o);
}
void photo_exit() {
  FH_PHOTO(nativeFilter)(nullptr, nullptr, -1);
  FH_PHOTO(nativeSet)(nullptr, nullptr, 0);
  sPhoto = sPhotoWaiting = false;
}
void photo_start() {
  sMenuOpen = false;
  FH_PHOTO(nativeSet)(nullptr, nullptr, 1);
  sPhotoWaiting = true;
  sPhotoWaitUntil = now_sec() + 0.7;
  sPhotoHideUi = false;
  sPhotoFilter = clampi(cfg("screen_filter", 0), 0, 20);
}
void photo_step_filter(int dir) {
  const int other = clampi(cfg("screen_filter2", 0), 0, 20);
  for (int i = 0; i < kFilterCount; ++i) {
    sPhotoFilter = ((sPhotoFilter + dir) % kFilterCount + kFilterCount) % kFilterCount;
    if (sPhotoFilter == 0 || sPhotoFilter != other) break;
  }
  FH_PHOTO(nativeFilter)(nullptr, nullptr, sPhotoFilter);
}
std::string photos_dir() {
  std::string dir;
  if (const char* pics = SDL_GetUserFolder(SDL_FOLDER_PICTURES)) dir = std::string(pics) + "Thornhollow";
  else dir = gUserDir + "/photos";
  return dir;
}
void photo_capture() {
  if (sPhotoCapture) return;
  const std::string dir = photos_dir();
  SDL_CreateDirectory(dir.c_str());
  const std::time_t t = std::time(nullptr);
  char stamp[40] = "photo";
  if (const std::tm* tm = std::localtime(&t)) std::strftime(stamp, sizeof(stamp), "%Y%m%d_%H%M%S", tm);
  char path[1200];
  std::snprintf(path, sizeof(path), "%s/Thornhollow_%s_%03d.png", dir.c_str(), stamp, static_cast<int>((SDL_GetTicks() % 1000)));
  aurora_fh_capture(path);
  sPhotoCapture = 1;
  sPhotoFlashAt = now_sec();
}
void photo_tick() {
  if (sPhotoWaiting) {
    if (FH_PHOTO(nativeState)(nullptr, nullptr) != 0) {
      sPhotoWaiting = false;
      sPhoto = true;
      FH_PHOTO(nativeFilter)(nullptr, nullptr, sPhotoFilter);
    } else if (now_sec() > sPhotoWaitUntil) {
      FH_PHOTO(nativeSet)(nullptr, nullptr, 0);
      sPhotoWaiting = false;
      toast("Photo mode isn't available during cutscenes or menus");
    }
    return;
  }
  if (!sPhoto) return;
  if (FH_PHOTO(nativeState)(nullptr, nullptr) == 0) { photo_exit(); return; }
  if (sPhotoCapture) {
    const int st = aurora_fh_capture_state();
    if (st == 2 || st == -1) {
      sPhotoCapture = 0;
      if (st == 2) fhAchPhoto();
      sPhotoNote = st == 2 ? "SAVED  \xC2\xB7  Pictures / Thornhollow" : "Couldn't save the picture";
      sPhotoNoteUntil = now_sec() + 2.5;
    }
  }
  const float kx = (key_down(SDL_SCANCODE_D) ? 1.f : 0.f) - (key_down(SDL_SCANCODE_A) ? 1.f : 0.f);
  const float ky = (key_down(SDL_SCANCODE_W) ? 1.f : 0.f) - (key_down(SDL_SCANCODE_S) ? 1.f : 0.f);
  const float kup = (key_down(SDL_SCANCODE_E) ? 1.f : 0.f) - (key_down(SDL_SCANCODE_Q) ? 1.f : 0.f);
  const float klx = (key_down(SDL_SCANCODE_L) ? 1.f : 0.f) - (key_down(SDL_SCANCODE_J) ? 1.f : 0.f);
  const float kly = (key_down(SDL_SCANCODE_I) ? 1.f : 0.f) - (key_down(SDL_SCANCODE_K) ? 1.f : 0.f);
  auto mix = [](float a, float b) { return std::clamp(a + b, -1.f, 1.f); };
  FH_PHOTO(nativeInput)(nullptr, nullptr, 0, mix(dead(gPad.lx), kx));
  FH_PHOTO(nativeInput)(nullptr, nullptr, 1, mix(-dead(gPad.ly), ky));
  FH_PHOTO(nativeInput)(nullptr, nullptr, 2, mix(dead(gPad.rt) - dead(gPad.lt), kup));
  FH_PHOTO(nativeInput)(nullptr, nullptr, 3, mix(dead(gPad.rx), klx));
  FH_PHOTO(nativeInput)(nullptr, nullptr, 4, mix(-dead(gPad.ry), kly));
  const ImGuiIO& io = ImGui::GetIO();
  float zoom = sPhotoZoomHeld - io.MouseWheel * 4.f;
  if (pad_down(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) || key_down(SDL_SCANCODE_Z)) zoom -= 1.f;
  if (pad_down(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) || key_down(SDL_SCANCODE_X)) zoom += 1.f;
  FH_PHOTO(nativeInput)(nullptr, nullptr, 5, std::clamp(zoom, -4.f, 4.f));
  float tilt = sPhotoTiltHeld;
  if (pad_down(SDL_GAMEPAD_BUTTON_DPAD_UP) || key_down(SDL_SCANCODE_UP)) tilt -= 1.f;
  if (pad_down(SDL_GAMEPAD_BUTTON_DPAD_DOWN) || key_down(SDL_SCANCODE_DOWN)) tilt += 1.f;
  FH_PHOTO(nativeInput)(nullptr, nullptr, 6, std::clamp(tilt, -1.f, 1.f));
  // Mouse: drag with the left button to look around, right button to slide the camera.
  if (!sPhotoOverButtons) {
    const float w = io.DisplaySize.x > 1.f ? io.DisplaySize.x : 1.f;
    if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.f))
      FH_PHOTO(nativeDrag)(nullptr, nullptr, -io.MouseDelta.x / w * 46.f, io.MouseDelta.y / w * 46.f);
    if (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 2.f))
      FH_PHOTO(nativeNudge)(nullptr, nullptr, -io.MouseDelta.x / w * 400.f, 0.f, io.MouseDelta.y / w * 400.f);
  }
  if (pad_hit(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || key_hit(SDL_SCANCODE_LEFT)) photo_step_filter(-1);
  if (pad_hit(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || key_hit(SDL_SCANCODE_RIGHT)) photo_step_filter(1);
  if (pad_hit(SDL_GAMEPAD_BUTTON_NORTH) || key_hit(SDL_SCANCODE_R)) FH_PHOTO(nativeReset)(nullptr, nullptr);
  if (pad_hit(SDL_GAMEPAD_BUTTON_WEST) || key_hit(SDL_SCANCODE_H)) sPhotoHideUi = !sPhotoHideUi;
  if (pad_hit(SDL_GAMEPAD_BUTTON_SOUTH) || key_hit(SDL_SCANCODE_SPACE) || key_hit(SDL_SCANCODE_RETURN)) photo_capture();
  if (pad_hit(SDL_GAMEPAD_BUTTON_EAST) || key_hit(SDL_SCANCODE_ESCAPE) || bind_hit("Photo")) {
    if (sPhotoHideUi) sPhotoHideUi = false;
    else photo_exit();
  }
}

// ---------------------------------------------------------------- drawing
// The in-game menu, drawn like the Android "PDA": a chamfered night-blue panel with scanlines, a cyan frame,
// bold monospace text and yellow values. Sizes are in Android dp (d), so the proportions match the phone.
bool pda_button(ImDrawList* dl, const std::string& label, float xRight, float y, float d, ImU32 line, ImU32 fill, float* outLeft) {
  const float ts = 12.5f * d, w = text_w(ts, label) + 18.f * d, h = 22.f * d;
  const ImVec2 a(xRight - w, y), b(xRight, y + h);
  const bool hover = !modal_active() && mouse_in(a, b);
  dl->AddRectFilled(a, b, hover ? ((fill & 0x00FFFFFF) | 0xCC000000) : fill, 4.f * d);
  dl->AddRect(a, b, line, 4.f * d, 0, std::max(1.f, d));
  text_at(dl, ts, ImVec2(a.x + 9.f * d, y + (h - ts) * 0.5f), line, label, false);
  if (outLeft) *outLeft = a.x;
  return hover && mouse_clicked();
}
void draw_menu(const Nav& nav) {
  ImGuiIO& io = ImGui::GetIO();
  const float W = io.DisplaySize.x, H = io.DisplaySize.y;
  const float d = std::min(H / 450.f, W / 800.f);
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  gPdaStyle = true;
  // Opens by rising and growing from the bottom of the screen, like the phone menu.
  const float e = static_cast<float>(std::clamp((now_sec() - sMenuAnimFrom) / 0.22, 0.0, 1.0));
  const float ease = 1.f - (1.f - e) * (1.f - e) * (1.f - e);
  const float pw = std::min(820.f * d, W * 0.90f), ph = H * 0.92f;
  const float px = (W - pw) * 0.5f, py = (H - ph) * 0.5f + (1.f - ease) * H * 0.10f;
  dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), col(0x02, 0x07, 0x10, static_cast<int>(0x99 * ease)));
  {
    const float cut = 18.f * d;
    const ImVec2 pts[8] = {{px + cut, py}, {px + pw - cut, py}, {px + pw, py + cut}, {px + pw, py + ph - cut},
                           {px + pw - cut, py + ph}, {px + cut, py + ph}, {px, py + ph - cut}, {px, py + cut}};
    // fill: 071526 at the top to 0C0820 at the bottom (three bands so the cut corners stay cut)
    const ImU32 top = col(0x07, 0x15, 0x26, 0xE6), bot = col(0x0C, 0x08, 0x20, 0xEE);
    auto mixc = [&](float t) {
      return col(static_cast<int>(0x07 + (0x0C - 0x07) * t), static_cast<int>(0x15 + (0x08 - 0x15) * t),
                 static_cast<int>(0x26 + (0x20 - 0x26) * t), static_cast<int>(0xE6 + (0xEE - 0xE6) * t));
    };
    const float t0 = cut / ph, t1 = 1.f - cut / ph;
    dl->AddConvexPolyFilled(pts, 3, top);
    { const ImVec2 q[4] = {pts[0], pts[1], pts[2], pts[7]}; dl->AddConvexPolyFilled(q, 4, top); }
    dl->AddRectFilledMultiColor(pts[7], pts[3], mixc(t0), mixc(t0), mixc(t1), mixc(t1));
    { const ImVec2 q[4] = {pts[6], pts[3], pts[4], pts[5]}; dl->AddConvexPolyFilled(q, 4, bot); }
    dl->PushClipRect(ImVec2(px, py), ImVec2(px + pw, py + ph), true);
    for (float y = py + 4.f * d; y < py + ph - 2.f * d; y += 6.f * d) {
      const float inset = y < py + cut ? cut - (y - py) : (y > py + ph - cut ? cut - (py + ph - y) : 0.f);
      dl->AddRectFilled(ImVec2(px + 2.f * d + inset, y), ImVec2(px + pw - 2.f * d - inset, y + 1.5f * d), col(0x38, 0xBD, 0xF8, 0x0D));
    }
    dl->PopClipRect();
    dl->AddRect(ImVec2(px + 6.f * d, py + 6.f * d), ImVec2(px + pw - 6.f * d, py + ph - 6.f * d), col(0xA8, 0x55, 0xF7, 0x66), 0.f, 0, std::max(1.f, d));
    dl->AddPolyline(pts, 8, col(0x38, 0xBD, 0xF8), ImDrawFlags_Closed, 2.2f * d);
  }
  const float padX = 20.f * d, padY = 14.f * d;
  const bool blocked = modal_active() || sList.dropRow >= 0;
  // header: title, PHOTO MODE, CLOSE
  const float hy = py + padY;
  text_at(dl, 16.f * d, ImVec2(px + padX, hy + 3.f * d), col(0x7D, 0xD3, 0xFC), extra_options() ? "EXTRA OPTIONS  //  PDA" : "SETTINGS  //  PDA", false);
  {
    float left = 0;
    if (pda_button(dl, "X CLOSE", px + pw - padX, hy, d, col(0xF8, 0x71, 0x71), col(0x3B, 0x0A, 0x14, 0x66), &left) && !blocked) sMenuOpen = false;
    if (pda_button(dl, "PHOTO MODE", left - 8.f * d, hy, d, col(0xFA, 0xCC, 0x15), col(0x24, 0x1A, 0x05, 0x66), nullptr) && !blocked) {
      sMenuOpen = false;
      photo_start();
    }
  }
  // tabs, between [L] and [R]
  const float ts = 12.5f * d, th = 26.f * d, ty = hy + 22.f * d + 8.f * d;
  const std::string lTxt = gPad.connected ? "[L]" : "[Q]", rTxt = gPad.connected ? "[R]" : "[E]";
  text_at(dl, ts, ImVec2(px + padX, ty + (th - ts) * 0.5f), col(0x38, 0xBD, 0xF8), lTxt, false);
  text_at(dl, ts, ImVec2(px + pw - padX - text_w(ts, rTxt), ty + (th - ts) * 0.5f), col(0x38, 0xBD, 0xF8), rTxt, false);
  const float stripX = px + padX + text_w(ts, lTxt) + 6.f * d, stripW = pw - padX * 2.f - text_w(ts, lTxt) - text_w(ts, rTxt) - 12.f * d;
  float total = 0;
  for (const auto& t : sTabs) total += text_w(ts, t) + 24.f * d + 6.f * d;
  const float squeeze = std::min(1.f, stripW / std::max(1.f, total));
  float tx = stripX + std::max(0.f, (stripW - total * squeeze) * 0.5f) + 3.f * d * squeeze;
  for (int i = 0; i < static_cast<int>(sTabs.size()); ++i) {
    const float fs = ts * squeeze;
    const float w = (text_w(ts, sTabs[i]) + 24.f * d) * squeeze;
    const ImVec2 a(tx, ty), b(tx + w, ty + th);
    const bool hover = !blocked && mouse_in(a, b);
    if (i == sTab) {
      dl->AddRectFilled(a, b, col(0x38, 0xBD, 0xF8), 3.f * d);
      dl->AddRect(a, b, col(0xFA, 0xCC, 0x15), 3.f * d, 0, std::max(1.f, d));
    } else {
      dl->AddRectFilled(a, b, hover ? col(0x13, 0x38, 0x5C, 0xCC) : col(0x0B, 0x1F, 0x36, 0x44), 3.f * d);
      dl->AddRect(a, b, col(0x38, 0xBD, 0xF8, 0x55), 3.f * d, 0, std::max(1.f, d));
    }
    text_at(dl, fs, ImVec2(tx + (w - text_w(fs, sTabs[i])) * 0.5f, ty + (th - fs) * 0.5f),
            i == sTab ? col(0x04, 0x10, 0x1C) : col(0x93, 0xC5, 0xFD), sTabs[i], false);
    if (hover && mouse_clicked() && i != sTab) set_tab(i);
    tx += w + 6.f * d * squeeze;
  }
  if (sDirty) rebuild();
  const float top = ty + th + 8.f * d, bottom = py + ph - padY - 22.f * d;
  sList.run(nav, px + padX, top, pw - padX * 2.f - 8.f * d, bottom - top, d * 0.5f);
  // footer, centred
  const std::string& tab = sTabs[sTab];
  const bool resettable = tab == "CAMERA" || tab == "CHARACTER" || tab == "CONTROLS" || tab == "CHEATS" || tab == "MODS";
  std::string foot = gPad.connected ? "[L/R] Tab   [D-Pad] Move   [A] Change   [B] Back" : "[Q/E] Tab   [Arrows] Move   [Enter] Change   [Esc] Back";
  if (resettable && extra_options()) foot += gPad.connected ? "   [X] Reset Mods" : "   [Del] Reset Mods";
  foot += gPad.connected ? "   [Y] Photo Mode" : "   [P] Photo Mode";
  const float fs = 11.5f * d;
  text_at(dl, fs, ImVec2(px + (pw - text_w(fs, foot)) * 0.5f, bottom + 9.f * d), col(0x7D, 0xD3, 0xFC), foot, false);
  gPdaStyle = false;
}

bool photo_button(ImDrawList* dl, const char* label, float& x, float y, float h, float u, bool* held = nullptr) {
  const float size = 20.f * u;
  const float w = text_w(size, label) + 30.f * u;
  const ImVec2 a(x, y), b(x + w, y + h);
  const bool hover = mouse_in(a, b);
  if (hover) sPhotoOverButtons = true;
  dl->AddRectFilled(a, b, hover ? col(40, 78, 104, 235) : col(8, 16, 20, 205), h * 0.5f);
  dl->AddRect(a, b, col(0x38, 0xBD, 0xF8, hover ? 255 : 120), h * 0.5f, 0, 1.5f * u);
  text_at(dl, size, ImVec2(x + 15.f * u, y + (h - size) * 0.5f), gTheme.text, label, false);
  x += w + 8.f * u;
  if (held) *held = hover && ImGui::IsMouseDown(ImGuiMouseButton_Left);
  return hover && mouse_clicked();
}
void draw_photo() {
  ImGuiIO& io = ImGui::GetIO();
  const float W = io.DisplaySize.x, H = io.DisplaySize.y, u = std::min(H / 1080.f, W / 1500.f);
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  sPhotoOverButtons = false;
  sPhotoZoomHeld = sPhotoTiltHeld = 0;
  const double flash = now_sec() - sPhotoFlashAt;
  if (flash >= 0.05 && flash < 0.31)
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), col(255, 255, 255, static_cast<int>(217 * (1.0 - (flash - 0.05) / 0.26))));
  if (sPhotoHideUi || sPhotoCapture) return;
  dl->AddCircleFilled(ImVec2(40.f * u, 38.f * u), 8.f * u, col(255, 80, 80), 20);
  text_at(dl, 25.f * u, ImVec2(58.f * u, 24.f * u), col(255, 255, 255), "PHOTO MODE");
  const std::string f = std::string("FILTER  \xC2\xB7  ") + (sPhotoFilter == 0 ? "None" : kFilterNames[sPhotoFilter]);
  text_at(dl, 25.f * u, ImVec2((W - text_w(25.f * u, f)) * 0.5f, 24.f * u), col(255, 255, 255), f);
  char lens[32];
  std::snprintf(lens, sizeof(lens), "LENS  %d\xC2\xB0", static_cast<int>(std::lround(FH_PHOTO(nativeFov)(nullptr, nullptr))));
  text_at(dl, 25.f * u, ImVec2(W - 30.f * u - text_w(25.f * u, lens), 24.f * u), col(255, 255, 255), lens);
  // Buttons for the mouse
  const float bh = 44.f * u, by = H - 64.f * u;
  float x = 28.f * u;
  bool held = false;
  if (photo_button(dl, "<  Filter", x, by, bh, u)) photo_step_filter(-1);
  if (photo_button(dl, "Filter  >", x, by, bh, u)) photo_step_filter(1);
  photo_button(dl, "Zoom In", x, by, bh, u, &held);
  if (held) sPhotoZoomHeld = -1.f;
  photo_button(dl, "Zoom Out", x, by, bh, u, &held);
  if (held) sPhotoZoomHeld = 1.f;
  photo_button(dl, "Tilt Left", x, by, bh, u, &held);
  if (held) sPhotoTiltHeld = -1.f;
  photo_button(dl, "Tilt Right", x, by, bh, u, &held);
  if (held) sPhotoTiltHeld = 1.f;
  if (photo_button(dl, "Reset", x, by, bh, u)) FH_PHOTO(nativeReset)(nullptr, nullptr);
  if (photo_button(dl, "Hide UI", x, by, bh, u)) sPhotoHideUi = true;
  if (photo_button(dl, "Exit", x, by, bh, u)) { photo_exit(); return; }
  {
    const std::string label = "TAKE PHOTO";
    const float w = text_w(23.f * u, label) + 50.f * u;
    const ImVec2 a(W - 28.f * u - w, by - 4.f * u), b(W - 28.f * u, by + bh + 4.f * u);
    if (mouse_in(a, b)) sPhotoOverButtons = true;
    if (button(dl, label, a, b, 23.f * u, true, false)) photo_capture();
  }
  const std::string keys = gPad.connected
                               ? "L-Stick Move   R-Stick Look   LT / RT Down / Up   LB / RB Zoom   D-Pad Filter, Tilt   A Photo   Y Reset   X Hide UI   B Exit"
                               : "WASD Move   Mouse Drag Look   Q / E Down / Up   Wheel Zoom   Arrows Filter, Tilt   Space Photo   R Reset   H Hide UI   Esc Exit";
  text_at(dl, 18.f * u, ImVec2(30.f * u, by - 34.f * u), col(225, 230, 235), keys);
  if (now_sec() < sPhotoNoteUntil) {
    const float w = text_w(26.f * u, sPhotoNote);
    text_at(dl, 26.f * u, ImVec2((W - w) * 0.5f, H * 0.8f), col(120, 190, 255), sPhotoNote);
  }
}

// ---------------------------------------------------------------- per-frame logic
bool capturing() { return sMenuOpen || sPhoto || sPhotoWaiting || launcher_active() || modal_active(); }
input::EventResult layer_event(const input::InputEvent& e, void*) {
  if (!capturing()) kbm_event(e);
  return capturing() ? input::EventResult::Consume : input::EventResult::Pass;
}
bool layer_captures(const input::InputSource&, void*) { return capturing(); }
input::PointerMode layer_pointer(void*) { return capturing() ? input::PointerMode::Visible : kbm_pointer(); }

bool sApplied = false, sWasCapturing = false;
double sCamTapAt = -10;
bool sCMenuSolo = false;
int sMoonSent = -1;

void menu_input(const Nav& nav) {
  if (modal_active()) return;
  if (sList.dropRow >= 0) return;
  if (nav.tabPrev) set_tab(sTab - 1);
  if (nav.tabNext) set_tab(sTab + 1);
  const std::string& tab = sTabs.empty() ? std::string() : sTabs[sTab];
  if ((nav.x || key_hit(SDL_SCANCODE_DELETE)) && extra_options() &&
      (tab == "CAMERA" || tab == "CHARACTER" || tab == "CONTROLS" || tab == "CHEATS" || tab == "MODS"))
    reset_mods();
  if (nav.y || key_hit(SDL_SCANCODE_P)) { photo_start(); return; }
  if (nav.back) sMenuOpen = false;
}

void game_input() {
  // Menu: its key (Enter), or L3 + R3 together
  const bool l3 = pad_down(SDL_GAMEPAD_BUTTON_LEFT_STICK), r3 = pad_down(SDL_GAMEPAD_BUTTON_RIGHT_STICK);
  const bool combo = l3 && r3 && (pad_hit(SDL_GAMEPAD_BUTTON_LEFT_STICK) || pad_hit(SDL_GAMEPAD_BUTTON_RIGHT_STICK));
  const bool alt = key_down(SDL_SCANCODE_LALT) || key_down(SDL_SCANCODE_RALT);  // Alt+Enter is fullscreen
  if (combo || (bind_hit("Menu") && !alt)) {
    open_menu();
    sCMenuSolo = false;
    sCamTapAt = -10;
    return;
  }
  if (bind_hit("Photo")) { photo_start(); return; }
  quicksave_keys();
  if (extra_options()) {
    // 360 free camera: its button toggles it (double-tap when it is a stick click); with it on, the C-Menu
    // button opens the C-Menu.
    const int camBtn = cfg("cam360_btn", kDefCam), cmBtn = cfg("cmenu_btn", kDefCMenu);
    if (am(2) != 0) {
      if (bind_hit("Cam360")) toggle_360();
      if (camBtn >= 0 && camBtn < SDL_GAMEPAD_BUTTON_COUNT && pad_hit(static_cast<SDL_GamepadButton>(camBtn))) {
        if (!is_stick_btn(camBtn)) {
          toggle_360();
        } else if (!(l3 && r3)) {
          const double t = now_sec();
          if (t - sCamTapAt < 0.3) { sCamTapAt = -10; toggle_360(); }
          else sCamTapAt = t;
        }
      }
    }
    if (am(1) != 0) {
      if (cmBtn >= 0 && cmBtn < SDL_GAMEPAD_BUTTON_COUNT) {
        const auto b = static_cast<SDL_GamepadButton>(cmBtn);
        if (is_stick_btn(cmBtn)) {
          // A stick click fires on release, so pressing both sticks for the menu never opens the C-Menu.
          if (pad_hit(b)) sCMenuSolo = !(l3 && r3);
          if (l3 && r3) sCMenuSolo = false;
          if (pad_released(b) && sCMenuSolo) { sCMenuSolo = false; FH_NAT(nativeCMenuButton)(nullptr, nullptr); }
        } else if (pad_hit(b)) {
          FH_NAT(nativeCMenuButton)(nullptr, nullptr);
        }
      }
    }
  }
  const int moon = pad_down(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) || bind_held("Moon") ? 1 : 0;
  if (moon != sMoonSent) { sMoonSent = moon; FH_NAT(nativeSetMoonHeld)(nullptr, nullptr, moon); }
}

// Test hook commands for the game (see fhpc_core.cpp for the shared ones):
//   menu | close | tab <n> | focus <n> | set <n> | photo | shot | pfilter <dir> | pexit | cam360 | cmenu
void test_tick() {
  std::string c;
  if (!test_next(c)) return;
  int b = 0;
  if (c == "menu") open_menu();
  else if (c == "close") sMenuOpen = false;
  else if (c.compare(0, 4, "tab ") == 0) { std::sscanf(c.c_str() + 4, "%d", &b); if (sDirty) rebuild(); set_tab(b); }
  else if (c == "photo") photo_start();
  else if (c == "shot") photo_capture();
  else if (c == "foxstart") fhPcStartFox();
  else if (c.compare(0, 9, "loadfile ") == 0) fhPcStartFile(c.c_str() + 9);
  else if (c.compare(0, 4, "bit ") == 0) { int id = 0; if (std::sscanf(c.c_str() + 4, "%i %d", &id, &b) == 2) fhPcSetBit(id, b); }
  else if (c.compare(0, 5, "warp ") == 0) { int id = 0; std::sscanf(c.c_str() + 5, "%i", &id); fhPcWarp(id); }
  else if (c == "cavetp") fhPcCaveTp();
  else if (c == "padtp") gFhTestPadTp = 1;
  else if (c == "padlog") gFhTestPadTp = 1000;
  else if (c.compare(0, 5, "hold ") == 0) std::sscanf(c.c_str() + 5, "%d", &gFhContactHold);
  else if (c.compare(0, 4, "use ") == 0) { std::sscanf(c.c_str() + 4, "%i", &gFhTestUseItem); }
  else if (c.compare(0, 7, "getbit ") == 0) { int id = 0; std::sscanf(c.c_str() + 7, "%i", &id); std::fprintf(stderr, "[test] bit 0x%x = %d\n", id, fhPcGetBit(id)); }
  else if (c.compare(0, 8, "chapter ") == 0) { std::sscanf(c.c_str() + 8, "%d", &b); fhPcStartChapter(b); }
  else if (c.compare(0, 4, "cfg ") == 0) { char k[64] = ""; if (std::sscanf(c.c_str() + 4, "%63s %d", k, &b) == 2) { cfg_set(k, b); apply_all_live(); sDirty = true; } }
  else if (c.compare(0, 8, "pfilter ") == 0) { std::sscanf(c.c_str() + 8, "%d", &b); photo_step_filter(b); }
  else if (c == "pexit") photo_exit();
  else if (c == "cam360") toggle_360();
  else if (c == "cmenu") FH_NAT(nativeCMenuButton)(nullptr, nullptr);
  else {
    if (sMenuOpen && sDirty) rebuild();
    test_apply_list(sList, c);
  }
}

// Test runs only: frame pacing, measured between calls (one per presented frame), appended to
// userdata/pc_frames.txt every 600 frames as "frames avg_ms max_ms over20ms over34ms".
void frame_log() {
  static Uint64 last = 0;
  static int n = 0, over20 = 0, over34 = 0;
  static double sum = 0, worst = 0;
  const Uint64 now = SDL_GetTicksNS();
  if (last != 0) {
    const double ms = (now - last) * 1e-6;
    ++n;
    sum += ms;
    worst = std::max(worst, ms);
    over20 += ms > 20.0 ? 1 : 0;
    over34 += ms > 34.0 ? 1 : 0;
  }
  last = now;
  if (n >= 600) {
    if (FILE* f = std::fopen((gUserDir + "/pc_frames.txt").c_str(), "a")) {
      std::fprintf(f, "%d %.2f %.1f %d %d\n", n, sum / n, worst, over20, over34);
      std::fclose(f);
    }
    n = over20 = over34 = 0;
    sum = worst = 0;
  }
}

void apply_first_frame() {
  sApplied = true;
  apply_all_live();
  if (cfg("upscaler_froze", 0) != 0) {
    const bool dlaa = cfg("upscaler_froze", 0) == 2;
    cfg_set("upscaler_froze", 0);
    toast(dlaa ? "DLAA was removed because it could freeze the game. DLSS and FSR are still in Graphics."
               : "The graphics card froze last time, so DLSS / FSR is now off. You can turn it back on in Graphics.", 10.0);
  } else if (cfg("hint_shown", 0) < 3) {
    cfg_set("hint_shown", cfg("hint_shown", 0) + 1);
    toast(gPad.connected ? "L3 + R3: Thornhollow menu   \xC2\xB7   " + kbm_name("Photo") + ": photo mode   \xC2\xB7   " + kbm_name("Full") + ": fullscreen"
                         : kbm_name("Menu") + ": Thornhollow menu   \xC2\xB7   " + kbm_name("Photo") + ": photo mode   \xC2\xB7   " + kbm_name("Full") + ": fullscreen",
          6.0);
  }
}
} // namespace

std::string photos_folder() { return photos_dir(); }
} // namespace fhpc

using namespace fhpc;

// Called from main() before anything reads the config: turns the saved settings into the FOXHOLLOW_* variables
// the game reads at start. Anything already set in the environment wins.
extern "C" void fhPcLoadSettingsEnv(const char* userDir) {
  gUserDir = userDir ? userDir : ".";
  for (char& c : gUserDir) if (c == '\\') c = '/';
  while (!gUserDir.empty() && gUserDir.back() == '/') gUserDir.pop_back();
  if (const char* base = SDL_GetBasePath()) gBaseDir = base;
  for (char& c : gBaseDir) if (c == '\\') c = '/';
  { const char* t = std::getenv("FOXHOLLOW_PC_TEST"); gTestOn = t != nullptr && t[0] == '1'; }
  apply_env(true);
}

// Called once after aurora is up (before the first frame): fonts, the window icon and the input layer.
extern "C" void fhPcInit(void) {
  ui_init_fonts();
  if (SDL_Window* w = aurora_get_window()) {
    std::vector<unsigned char> file, rgba;
    int iw = 0, ih = 0;
    if (read_file(gBaseDir + "assets/icon.png", file) && png_decode(file, rgba, iw, ih)) {
      if (SDL_Surface* s = SDL_CreateSurfaceFrom(iw, ih, SDL_PIXELFORMAT_RGBA32, rgba.data(), iw * 4)) {
        SDL_SetWindowIcon(w, s);
        SDL_DestroySurface(s);
      }
    }
  }
  aurora_fh_capture_writer(fh_write_png);
  sLayer = input::register_layer({
      .label = "pockethollow.pc.menu",
      .priority = 140,
      .onEvent = layer_event,
      .capturesSource = layer_captures,
      .pointerMode = layer_pointer,
  });
}

bool fhpc::ui_capturing() { return capturing(); }
// Called every frame while the frame is open for drawing.
extern "C" void fhPcDraw(void) {
  if (ImGui::GetCurrentContext() == nullptr) return;
  if (!sApplied) apply_first_frame();
  upscaler_tick();
  fhAdpfReportFrame(0);  // the game's per-frame services: quick save, live resolution and aspect changes
  poll_input();
  dialog_pump();
  test_tick();
  if (gTestOn) frame_log();
  gyro_tick();
  ach_tick();
  const bool altEnter = key_hit(SDL_SCANCODE_RETURN) && (key_down(SDL_SCANCODE_LALT) || key_down(SDL_SCANCODE_RALT));
  if ((bind_hit("Full") && !modal_active()) || altEnter) {
    cfg_set("fullscreen", cfg("fullscreen", 1) ? 0 : 1);
    apply_fullscreen();
    sDirty = true;
  }
  quicksave_tick();
  ImGuiIO& io = ImGui::GetIO();
  const float u = std::min(io.DisplaySize.y / 1080.f, io.DisplaySize.x / 1500.f);
  Nav nav{};
  if (sPhoto || sPhotoWaiting) {
    photo_tick();
  } else if (sMenuOpen) {
    nav = read_nav();
    if (altEnter) nav.accept = false;
    if (sDirty) rebuild();
    menu_input(nav);
  } else if (!modal_active()) {
    game_input();
  }
  if (capturing() != sWasCapturing) {
    sWasCapturing = capturing();
    input::reconcile();
  }
  const bool hideAll = sPhoto && (sPhotoHideUi || sPhotoCapture);
  if (!hideAll) draw_stats(u, sPhoto ? 56.f * u : 0.f);
  if (sMenuOpen) {
    draw_menu(nav);
    modal_run(nav, u);
  }
  if (sPhoto) draw_photo();
  if (!hideAll) {
    draw_achievement(u);
    draw_toast(u);
  }
}

#endif // !__ANDROID__
