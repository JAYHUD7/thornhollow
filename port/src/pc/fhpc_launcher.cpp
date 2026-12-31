// Thornhollow PC layer: the launcher shown before the game starts.
#ifndef __ANDROID__
#include "fhpc.h"

#include <aurora/event.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

extern "C" {
int fhQuitRequested(void);
int fhConfigFullscreen(void);
}

namespace fhpc {
std::string photos_folder();
namespace {
bool sActive = false;
int sPage = 0, sZone = 1;  // zone 0 = sidebar, 1 = page
int sPlayFocus = 0;
List sList;
bool sDirty = true;
bool sLaunch = false, sQuit = false;
double sLaunchAt = 0, sOpenedAt = 0, sPageAt = 0;
float sIndicatorY = -1;
Image sBg, sLogo;
float sLogoAlpha = -1;  // the emblem: bright on the Play page, a faint mark behind the others
int sStartRenderer = 0, sStartMsaa = 0;

const char* const kPages[] = {"Play", "Graphics", "Controls", "Mods", "Stats", "Saves", "Trophies", "What's New"};
const char* const kPageSub[] = {
    "", "Resolution, upscaling, display and language", "Every key, mouse button and controller button",
    "Texture packs, reflections and gameplay extras", "The performance overlay shown while you play",
    "Back up your saves or bring them in from another device", "What you've unlocked, and how to get the rest", "What changed in each version"};
constexpr int kPageCount = 8, kTrophyPage = 6, kNewsPage = 7;

// The launcher's own colours, taken from the emblem: dark ink, gold and teal. The in-game menu keeps its own.
const ImU32 kInk = IM_COL32(22, 15, 4, 255);
const Theme kLauncherTheme = {
    IM_COL32(72, 214, 196, 255),   // accent (teal)
    IM_COL32(16, 74, 72, 238),     // accentDim
    IM_COL32(10, 20, 26, 246),     // panel
    IM_COL32(236, 186, 92, 120),   // panelEdge
    IM_COL32(232, 240, 240, 255),  // text
    IM_COL32(140, 160, 166, 255),  // textDim
    IM_COL32(40, 58, 60, 235),     // rowFocus
    IM_COL32(255, 255, 255, 26),   // rowHover
    IM_COL32(245, 158, 60, 255),   // warn
    IM_COL32(126, 234, 220, 255),  // accentHi
    IM_COL32(150, 190, 190, 255),  // line
    IM_COL32(236, 186, 92, 255),   // value (gold)
    IM_COL32(255, 255, 255, 24),   // hover
};
struct ThemeScope {
  Theme before = gTheme;
  ThemeScope() { gTheme = kLauncherTheme; }
  ~ThemeScope() { gTheme = before; }
};

// ---- disc info, refreshed when the choice changes
std::string sDisc, sDiscProblem, sDiscName, sDiscSize;
void refresh_disc() {
  sDisc = disc_path();
  sDiscProblem = sDisc.empty() ? "No disc selected" : disc_problem(sDisc);
  std::string p = sDisc;
  for (char& c : p) if (c == '\\') c = '/';
  const size_t slash = p.find_last_of('/');
  sDiscName = slash == std::string::npos ? p : p.substr(slash + 1);
  const long long size = sDisc.empty() ? -1 : file_size(sDisc);
  char b[32] = "";
  if (size > 0) std::snprintf(b, sizeof(b), "%.2f GB", size / 1073741824.0);
  sDiscSize = b;
}
void pick_disc() {
  dialog_open("Choose your Star Fox Adventures disc", "GameCube disc (iso, rvz, gcm, ciso, gcz, wia)", "iso;rvz;gcm;ciso;gcz;wia",
              [](std::string path) {
                const std::string problem = disc_problem(path);
                if (!problem.empty()) { toast(problem, 4.0); return; }
                cfg_set_str("disc", path);
                refresh_disc();
                toast("Disc selected");
              });
}
void open_folder(const std::string& path) {
  SDL_CreateDirectory(path.c_str());
  std::string url = "file:///" + path;
  for (char& c : url) if (c == '\\') c = '/';
  SDL_OpenURL(url.c_str());
}
void request_launch() {
  if (update_state() == UpDownloading || update_state() == UpUnpacking) { toast("The update is still being installed"); return; }
  if (sLaunch) return;
  refresh_disc();
  if (!sDiscProblem.empty()) {
    toast(sDisc.empty() ? "Choose your game disc first" : sDiscProblem, 3.5);
    sPage = 0;
    sZone = 1;
    sPlayFocus = 1;
    return;
  }
  sLaunch = true;
  sLaunchAt = now_sec();
}

// ---------------------------------------------------------------- pages
Row hinted(Row r, const std::string& hint) { r.hint = hint; return r; }

void build_graphics() {
  auto& rows = sList.rows;
  sList.twoColumns = true;
  rows.push_back(row_header("DISPLAY"));
  rows.push_back(row_cfg("Resolution Scale", "scale", 0,
                         {"Auto (match the screen)", "1.0x (480p)", "1.5x (720p)", "2.0x (960p)", "2.5x (1200p)", "3.0x (1440p)",
                          "4.0x (1920p)", "5.0x (2400p)", "6.0x (2880p)", "8.0x (3840p)"},
                         [](int) { cfg_set("gfx_preset", 0); }));
  rows.push_back(row_upscaler([] { cfg_set("gfx_preset", 0); }));
  rows.push_back(row_upscale_quality([] { cfg_set("gfx_preset", 0); }));
  rows.push_back(row_cfg("Simple Upscaling", "fsr_mode", 0, {"Off", "Ultra Quality", "Quality", "Balanced", "Performance"},
                         [](int) { cfg_set("gfx_preset", 0); }));
  rows.push_back(hinted(row_cfg("Supersampling", "ssaa", 0, {"Off", "1.5x", "2x", "3x"}, [](int) { cfg_set("gfx_preset", 0); }),
                        "Draws the game above your screen's resolution and shrinks it: the cleanest edges and textures."));
  rows.push_back(hinted(row_cfg("Draw Distance", "draw_dist", 0, {"Original", "1.5x", "2x", "3x"}, [](int) { cfg_set("gfx_preset", 0); }),
                        "How far away creatures, plants and objects appear and stay visible."));
  rows.push_back(hinted(row_cfg("Shadow Quality", "shadow_hq", 0, {"Original", "High"}, [](int) { cfg_set("gfx_preset", 0); }),
                        "Every character gets a full-detail shadow, not only the nearest few."));
  rows.push_back(hinted(row_cfg("Frame Rate", "fps_rate", fps_default(), fps_options()),
                        "Smoothest when it matches your screen's refresh rate. With V-Sync on, the game can't go above that rate."));
  rows.push_back(row_cfg("Aspect Ratio", "aspect", 0, {"16:9", "20:9", "4:3", "21:9 Ultrawide", "32:9 Super Ultrawide", "Match Screen"}));
  rows.push_back(row_cfg("Simple Upscaling Sharpness", "fsr_sharp", 1, {"Lite (Fast)", "Edge-Adaptive"}));
  rows.push_back(row_cfg("Ultrawide HUD Position", "hud_spread", 0, {"Screen Edges", "Near the Edges", "Halfway", "Near the Middle", "Middle (16:9)"}));
  rows.push_back(row_cfg("Fullscreen", "fullscreen", 1, kOffOn));
  rows.push_back(row_cfg("Anisotropic Filtering", "aniso", 0, {"16x", "8x", "4x", "2x", "1x"}, [](int) { cfg_set("gfx_preset", 0); }));
  rows.push_back(row_cfg("V-Sync", "vsync", 1, kOffOn));
  rows_hdr(rows);
  rows.push_back(row_note("NVIDIA DLSS \xC2\xA9 NVIDIA Corporation  \xC2\xB7  AMD FidelityFX Super Resolution \xC2\xA9 Advanced Micro Devices, Inc."));
  rows.push_back(row_header("SYSTEM"));
  rows.push_back(hinted(row_cfg("Graphics API", "renderer", 0, {"Auto (Direct3D 12)", "Direct3D 12", "Vulkan", "Direct3D 11"}),
                        "Leave on Auto unless you have a problem."));
  rows.push_back(hinted(row_cfg("Language", "language", 0, {"English", "Francais", "Deutsch", "Italiano", "Espanol"}),
                        "Text and voices where the disc has them."));
  rows.push_back(row_header("LAUNCHER"));
  rows.push_back(row_cfg("Check for Updates", "update_check", 1, kOffOn));
  rows.push_back(hinted(row_cfg("Show This Launcher at Startup", "show_launcher", 1, kOffOn),
                        "When off, the game starts straight away. Hold Shift while starting to see the launcher again."));
}

struct PadBind {
  const char* gc;
  const char* label;
};
const PadBind kPadBinds[] = {{"A", "A Button"}, {"B", "B Button"}, {"X", "X Button"},   {"Y", "Y Button"},
                             {"Z", "Z Button"}, {"L", "L Trigger"}, {"R", "R Trigger"}, {"Start", "Start"}};
// ---- CONTROLS page: laid out like an emulator's pad setup. One card per part of the GameCube pad, one box per
// input; click a box (or press A on it) and then press the button or key it should use.
int sCtlDevice = 0;   // 0 = controller, 1 = keyboard
int sCtlFocus = 0;
void bind_pad(const std::string& gc, const std::string& label, bool trigger) {
  if (!gPad.connected) { toast("Connect a controller first"); return; }
  const std::string key = "padmap_" + gc;
  capture_open(label, false, "Default", "", [key, trigger](int result, int code) {
    if (result == 1) {
      if (!trigger && code >= 100) { toast("Triggers can only be used for L and R"); return; }
      if (native_button_id(code)[0] == '\0') { toast("That button can't be used here"); return; }
      if (code == cfg("cam360_btn", SDL_GAMEPAD_BUTTON_RIGHT_STICK) || code == cfg("cmenu_btn", SDL_GAMEPAD_BUTTON_LEFT_STICK)) {
        toast("That button is used for the 360\xC2\xB0 camera or the C-Menu");
        return;
      }
      cfg_set(key, code);
    } else if (result == 2) {
      cfg_set(key, -1);
    }
  });
}
int pad_default(const std::string& gc) {
  const bool nin = cfg("pad_prof", 0) == 3;
  if (gc == "A") return nin ? SDL_GAMEPAD_BUTTON_EAST : SDL_GAMEPAD_BUTTON_SOUTH;
  if (gc == "B") return nin ? SDL_GAMEPAD_BUTTON_SOUTH : SDL_GAMEPAD_BUTTON_EAST;
  if (gc == "X") return nin ? SDL_GAMEPAD_BUTTON_NORTH : SDL_GAMEPAD_BUTTON_WEST;
  if (gc == "Y") return nin ? SDL_GAMEPAD_BUTTON_WEST : SDL_GAMEPAD_BUTTON_NORTH;
  if (gc == "Z") return SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER;
  if (gc == "Start") return SDL_GAMEPAD_BUTTON_START;
  if (gc == "L") return 100;
  if (gc == "R") return 101;
  if (gc == "Up") return SDL_GAMEPAD_BUTTON_DPAD_UP;
  if (gc == "Down") return SDL_GAMEPAD_BUTTON_DPAD_DOWN;
  if (gc == "Left") return SDL_GAMEPAD_BUTTON_DPAD_LEFT;
  return SDL_GAMEPAD_BUTTON_DPAD_RIGHT;
}
struct CtlItem {
  ImVec2 a, b;
  std::function<void()> act;
};
void draw_controls(const Nav& nav, float x, float y, float w, float h, float u, bool active) {
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  ImGuiIO& io = ImGui::GetIO();
  const bool blocked = modal_active();
  const ImU32 kYellow = gTheme.value, kCyan = gTheme.accent;
  std::vector<CtlItem> items;
  const bool mouseMoved = io.MouseDelta.x != 0.f || io.MouseDelta.y != 0.f;
  // A focusable box. Returns true when it has the focus (for drawing).
  auto item = [&](ImVec2 a, ImVec2 b, std::function<void()> act) {
    const int index = static_cast<int>(items.size());
    items.push_back({a, b, std::move(act)});
    if (!blocked && mouse_in(a, b)) {
      if (mouseMoved) { sCtlFocus = index; sZone = 1; }
      if (mouse_clicked()) { sCtlFocus = index; sZone = 1; items.back().act(); }
    }
    return active && sCtlFocus == index;
  };
  auto chip = [&](float cx, float cy, const std::string& label, const std::string& value, std::function<void()> act) {
    const float ts = 20.f * u, hh = 46.f * u;
    const float ww = text_w(ts, label) + text_w(ts, value) + 46.f * u;
    const ImVec2 a(cx, cy), b(cx + ww, cy + hh);
    const bool f = item(a, b, std::move(act));
    dl->AddRectFilled(a, b, f ? gTheme.rowFocus : col(255, 255, 255, 14), 8.f * u);
    dl->AddRect(a, b, f ? kYellow : with_alpha(gTheme.line, 40), 8.f * u, 0, (f ? 2.5f : 1.2f) * u);
    text_at(dl, ts, ImVec2(a.x + 16.f * u, a.y + (hh - ts) * 0.5f), gTheme.text, label);
    text_at(dl, ts, ImVec2(b.x - 16.f * u - text_w(ts, value), a.y + (hh - ts) * 0.5f), kYellow, value);
    return ww + 10.f * u;
  };

  // ---- device switch
  float cy = y;
  {
    static const char* const names[2] = {"Controller", "Mouse & Keyboard"};
    const float sw = 250.f * u, sh = 50.f * u;
    for (int i = 0; i < 2; ++i) {
      const ImVec2 a(x + i * sw, cy), b(x + (i + 1) * sw, cy + sh);
      const bool f = item(a, b, [i] { sCtlDevice = i; });
      const bool on = sCtlDevice == i;
      dl->AddRectFilled(a, b, on ? kCyan : col(255, 255, 255, 14), 8.f * u, i == 0 ? ImDrawFlags_RoundCornersLeft : ImDrawFlags_RoundCornersRight);
      dl->AddRect(a, b, f ? kYellow : with_alpha(gTheme.line, 40), 8.f * u, i == 0 ? ImDrawFlags_RoundCornersLeft : ImDrawFlags_RoundCornersRight, (f ? 2.5f : 1.2f) * u);
      const float ts = 21.f * u;
      text_at(dl, ts, ImVec2((a.x + b.x - text_w(ts, names[i])) * 0.5f, a.y + (sh - ts) * 0.5f), on ? col(0x04, 0x10, 0x1C) : gTheme.textDim, names[i], !on);
    }
    std::string status = sCtlDevice == 0 ? (gPad.connected ? gPad.name : "No controller found - plug one in any time") : "Takes over as soon as you touch it";
    if (status.size() > 52) status = status.substr(0, 50) + "...";
    dl->AddCircleFilled(ImVec2(x + sw * 2.f + 30.f * u, cy + sh * 0.5f), 6.f * u, sCtlDevice == 0 && !gPad.connected ? col(120, 130, 140) : kCyan, 16);
    text_at(dl, 20.f * u, ImVec2(x + sw * 2.f + 46.f * u, cy + (sh - 20.f * u) * 0.5f), gTheme.textDim, status);
    cy += sh + 14.f * u;
  }
  // ---- options
  {
    float cx = x;
    if (sCtlDevice == 0) {
      static const char* const profs[] = {"Auto", "Xbox", "PlayStation", "Nintendo"};
      static const char* const rumble[] = {"Off", "Low", "Medium", "Full"};
      cx += chip(cx, cy, "Button Layout", profs[clampi(cfg("pad_prof", 0), 0, 3)], [] { cfg_set("pad_prof", (cfg("pad_prof", 0) + 1) % 4); });
      cx += chip(cx, cy, "Vibration", rumble[clampi(cfg("rumble_lvl", 3), 0, 3)], [] { cfg_set("rumble_lvl", (cfg("rumble_lvl", 3) + 1) % 4); });
      cx += chip(cx, cy, "Swap Sticks", cfg("pad_swap_sticks", 0) ? "On" : "Off", [] { cfg_set("pad_swap_sticks", cfg("pad_swap_sticks", 0) ? 0 : 1); });
    } else {
      cx += chip(cx, cy, "Use It", cfg("kb_on", 1) ? "On" : "Off", [] { cfg_set("kb_on", cfg("kb_on", 1) ? 0 : 1); });
      cx += chip(cx, cy, "Mouse Look", cfg("mouse_look", 1) ? "On" : "Off", [] { cfg_set("mouse_look", cfg("mouse_look", 1) ? 0 : 1); });
      cx += chip(cx, cy, "Mouse Speed", kbm_sens_options()[clampi(cfg("mouse_sens", 5), 0, 11)], [] { cfg_set("mouse_sens", (cfg("mouse_sens", 5) + 1) % 12); });
      static const char* const layouts[] = {"Side Buttons", "No Side Buttons", "Your Own"};
      const int layout = kbm_layout();
      cx += chip(cx, cy, "Mouse Type", layouts[layout], [layout] {
        const int next = layout == 0 ? 1 : 0;
        if (layout != 2) { kbm_set_layout(next); return; }
        confirm_open("REPLACE YOUR KEYS?", "Your own keys are replaced by the standard layout.", "Replace", false, [] { kbm_set_layout(0); });
      });
    }
    if (sCtlDevice == 0) cx += chip(cx, cy, "Reset", "Default", [] {
      { cfg_erase_prefix("padmap_"); cfg_set("pad_swap_sticks", 0); toast("Controller buttons are back to default"); }
    });
    cy += 46.f * u + 18.f * u;
  }
  // ---- the pad, one card per part
  struct Entry {
    const char* label;     // shown in the row
    const char* id;        // cfg name part (padmap_<id> / key_<id>); for the controller's sticks: nullptr = fixed
    ImU32 glyph;           // colour of the round badge
    const char* badge;     // letter in the badge
  };
  const ImU32 gGrey = col(0xB8, 0xC4, 0xD0), gRed = col(0xE5, 0x48, 0x4D), gA = col(0x2D, 0xC6, 0xA8), gZ = col(0x8B, 0x6C, 0xF0), gC = col(0xF2, 0xC0, 0x2E);
  if (sCtlDevice == 1) {
    // ---- mouse and keyboard: every key by what it does. Click a box, press the key.
    static const char* const move[] = {"MainUp", "MainDown", "MainLeft", "MainRight", "Walk", "X", "Moon"};
    static const char* const map[] = {"Up", "Down", "Left", "Right"};
    static const char* const act[] = {"A", "B", "R", "L", "Y", "Z", "Start"};
    static const char* const own[] = {"Menu", "QuickSave", "QuickLoad", "Full"};
    static const char* const itemsMenu[] = {"CMenu", "ItemUp", "ItemDown", "PageNext", "PagePrev"};
    static const char* const cam[] = {"CUp", "CDown", "CLeft", "CRight", "Cam360", "Photo"};
    const float gap = 18.f * u, cw = (w - gap * 2.f) / 3.f, head = 40.f * u, foot = 8.f * u, between = 12.f * u, tipH = 62.f * u;
    const float rh = std::min(48.f * u, (y + h - tipH - cy - between - 2.f * (head + foot)) / 11.f);
    std::string tip = "Click a box, then press the key, mouse button or wheel to use. A key can only be in one place: pick a used one and the two swap.";
    auto kcard = [&](float left, float top, const char* title, const char* const* names, int count) {
      const float ch = head + count * rh + foot;
      dl->AddRectFilled(ImVec2(left, top), ImVec2(left + cw, top + ch), col(8, 16, 22, 170), 12.f * u);
      dl->AddRect(ImVec2(left, top), ImVec2(left + cw, top + ch), with_alpha(gTheme.line, 40), 12.f * u, 0, 1.2f * u);
      text_at(dl, 19.f * u, ImVec2(left + 18.f * u, top + 11.f * u), kCyan, title);
      for (int i = 0; i < count; ++i) {
        const bool fixed = names[i][0] == '\0';
        const int bind = fixed ? 0 : kbm_index(names[i]);
        const float ry = top + head + i * rh;
        const ImVec2 ba(left + cw - 190.f * u, ry + 3.f * u), bb(left + cw - 14.f * u, ry + rh - 3.f * u);
        const std::string label = fixed ? "Thornhollow Menu" : kKeyBinds[bind].label;
        float ls = 21.f * u;
        const float lroom = ba.x - left - 28.f * u;
        if (text_w(ls, label) > lroom) ls *= lroom / text_w(ls, label);
        text_at(dl, ls, ImVec2(left + 18.f * u, ry + (rh - ls) * 0.5f), gTheme.text, label);
        const int code = fixed ? SDL_SCANCODE_ESCAPE : kbm_code(bind);
        const bool f = !fixed && item(ba, bb, [bind] { kbm_rebind(bind); });
        if (f) tip = std::string(kKeyBinds[bind].label) + ":  " + kKeyBinds[bind].hint;
        dl->AddRectFilled(ba, bb, f ? gTheme.rowFocus : col(255, 255, 255, fixed ? 8 : 14), 7.f * u);
        dl->AddRect(ba, bb, f ? kYellow : (fixed ? col(255, 255, 255, 22) : with_alpha(gTheme.line, 40)), 7.f * u, 0, (f ? 2.5f : 1.2f) * u);
        const std::string text = kbm_code_name(code);
        float ts = 20.f * u;
        const float room = bb.x - ba.x - 14.f * u;
        if (text_w(ts, text) > room) ts *= room / text_w(ts, text);
        const ImU32 color = fixed ? gTheme.textDim : (code == 0 ? gTheme.warn : (code != kKeyBinds[bind].def ? kYellow : gTheme.text));
        text_at(dl, ts, ImVec2((ba.x + bb.x - text_w(ts, text)) * 0.5f, (ba.y + bb.y - ts) * 0.5f), color, text, false);
      }
      return ch + between;
    };
    const float x1 = x + cw + gap, x2 = x + (cw + gap) * 2.f;
    kcard(x, cy + kcard(x, cy, "MOVE", move, 7), "MAP", map, 4);
    kcard(x1, cy + kcard(x1, cy, "ACTIONS", act, 7), "THORNHOLLOW", own, 4);
    kcard(x2, cy + kcard(x2, cy, "ITEM MENU", itemsMenu, 5), "CAMERA", cam, 6);
    dl->AddText(font(), 20.f * u, ImVec2(x, y + h - tipH + 10.f * u), gTheme.textDim, tip.c_str(), nullptr, w);
  } else {
  const bool kb = false;
  const Entry buttons[] = {{"A", "A", gA, "A"}, {"B", "B", gRed, "B"}, {"X", "X", gGrey, "X"}, {"Y", "Y", gGrey, "Y"}, {"Z", "Z", gZ, "Z"}, {"Start", "Start", gGrey, "S"}};
  const Entry stick[] = {{"Up", "MainUp", gGrey, "^"}, {"Down", "MainDown", gGrey, "v"}, {"Left", "MainLeft", gGrey, "<"}, {"Right", "MainRight", gGrey, ">"}};
  const Entry cstick[] = {{"Up", "CUp", gC, "^"}, {"Down", "CDown", gC, "v"}, {"Left", "CLeft", gC, "<"}, {"Right", "CRight", gC, ">"}};
  const Entry trig[] = {{"L", "L", gGrey, "L"}, {"R", "R", gGrey, "R"}, {"Items", "CMenu", gC, "I"}, {"Walk", "Walk", gGrey, "W"}};
  const Entry dpad[] = {{"Up", "Up", gGrey, "^"}, {"Down", "Down", gGrey, "v"}, {"Left", "Left", gGrey, "<"}, {"Right", "Right", gGrey, ">"}};
  const float gapX = 18.f * u, colW = (w - gapX * 2.f) / 3.f, rowH = 48.f * u, headH = 44.f * u;
  auto card = [&](float cx, float top, const char* title, const Entry* list, int count, int kind) {  // kind: 0 buttons, 1 main stick, 2 c-stick
    const float ch = headH + count * rowH + 10.f * u;
    const ImVec2 a(cx, top), b(cx + colW, top + ch);
    dl->AddRectFilled(a, b, col(8, 16, 22, 170), 12.f * u);
    dl->AddRect(a, b, with_alpha(gTheme.line, 40), 12.f * u, 0, 1.2f * u);
    text_at(dl, 19.f * u, ImVec2(a.x + 18.f * u, a.y + 13.f * u), kCyan, title);
    for (int i = 0; i < count; ++i) {
      const Entry& e = list[i];
      const float ry = top + headH + i * rowH;
      const ImVec2 c(a.x + 34.f * u, ry + rowH * 0.5f);
      dl->AddCircleFilled(c, 15.f * u, e.glyph, 24);
      const std::string badge = e.badge;
      if (badge == "^" || badge == "v" || badge == "<" || badge == ">") {
        const float r = 7.f * u;
        const ImVec2 dir = badge == "^" ? ImVec2(0, -1) : badge == "v" ? ImVec2(0, 1) : badge == "<" ? ImVec2(-1, 0) : ImVec2(1, 0);
        const ImVec2 perp(-dir.y, dir.x);
        dl->AddTriangleFilled(ImVec2(c.x + dir.x * r, c.y + dir.y * r), ImVec2(c.x - dir.x * r * 0.6f + perp.x * r, c.y - dir.y * r * 0.6f + perp.y * r),
                              ImVec2(c.x - dir.x * r * 0.6f - perp.x * r, c.y - dir.y * r * 0.6f - perp.y * r), col(0x04, 0x10, 0x1C));
      } else {
        text_at(dl, 19.f * u, ImVec2(c.x - text_w(19.f * u, badge) * 0.5f, c.y - 9.5f * u), col(0x04, 0x10, 0x1C), badge, false);
      }
      text_at(dl, 23.f * u, ImVec2(a.x + 62.f * u, ry + (rowH - 23.f * u) * 0.5f), gTheme.text, e.label);
      // the binding box
      const ImVec2 ba(b.x - 16.f * u - std::min(230.f * u, colW * 0.52f), ry + 5.f * u), bb(b.x - 16.f * u, ry + rowH - 5.f * u);
      std::string text;
      bool fixed = false, isDefault = false;
      if (kb) {
      } else if (kind != 0) {
        const bool swap = cfg("pad_swap_sticks", 0) != 0;
        text = ((kind == 1) != swap) ? "Left Stick" : "Right Stick";
        fixed = true;
      } else {
        const int v = cfg(std::string("padmap_") + e.id, -1);
        isDefault = v < 0;
        text = v == -2 ? "Not Used" : pad_button_label(v >= 0 ? v : pad_default(e.id));
      }
      bool f = false;
      if (!fixed) {
        const std::string id = e.id, label = std::string(title) + " " + e.label;
        const bool trigger = id == "L" || id == "R";
        f = item(ba, bb, [id, label, trigger] { bind_pad(id, label, trigger); });
      }
      dl->AddRectFilled(ba, bb, f ? gTheme.rowFocus : (fixed ? col(255, 255, 255, 8) : col(255, 255, 255, 14)), 7.f * u);
      dl->AddRect(ba, bb, f ? kYellow : (fixed ? col(255, 255, 255, 22) : with_alpha(gTheme.line, 40)), 7.f * u, 0, (f ? 2.5f : 1.2f) * u);
      float ts = 20.f * u;
      const float room = bb.x - ba.x - 16.f * u;
      if (text_w(ts, text) > room) ts *= room / text_w(ts, text);
      text_at(dl, ts, ImVec2((ba.x + bb.x - text_w(ts, text)) * 0.5f, (ba.y + bb.y - ts) * 0.5f),
              fixed ? gTheme.textDim : (isDefault || kb ? gTheme.text : kYellow), text, false);
    }
    return ch + 16.f * u;
  };
  const float c0 = x, c1 = x + colW + gapX, c2 = x + (colW + gapX) * 2.f;
  card(c0, cy, "BUTTONS", buttons, 6, 0);
  const float h1 = card(c1, cy, "CONTROL STICK", stick, 4, 1);
  card(c1, cy + h1, kb ? "TRIGGERS AND EXTRAS" : "TRIGGERS", trig, kb ? 4 : 2, 0);
  const float h2 = card(c2, cy, "C-STICK", cstick, 4, 2);
  card(c2, cy + h2, "D-PAD", dpad, 4, 0);
  {
    const std::string tip = "Click a box, then press the button to use.  Gold = changed by you.  Sticks follow Swap Sticks.";
    dl->AddText(font(), 18.f * u, ImVec2(c0, cy + headH + 6 * rowH + 30.f * u), gTheme.textDim, tip.c_str(), nullptr, colW);
  }
  }

  // ---- keyboard / pad focus movement: to the nearest box in that direction
  const int n = static_cast<int>(items.size());
  sCtlFocus = clampi(sCtlFocus, 0, n - 1);
  if (active && !blocked) {
    const int dx = nav.right ? 1 : (nav.left ? -1 : 0), dy = nav.down ? 1 : (nav.up ? -1 : 0);
    if (dx != 0 || dy != 0) {
      const ImVec2 from((items[sCtlFocus].a.x + items[sCtlFocus].b.x) * 0.5f, (items[sCtlFocus].a.y + items[sCtlFocus].b.y) * 0.5f);
      int best = -1;
      float bestScore = 1e30f;
      for (int i = 0; i < n; ++i) {
        if (i == sCtlFocus) continue;
        const ImVec2 to((items[i].a.x + items[i].b.x) * 0.5f, (items[i].a.y + items[i].b.y) * 0.5f);
        const float along = dx != 0 ? (to.x - from.x) * dx : (to.y - from.y) * dy;
        const float across = dx != 0 ? std::fabs(to.y - from.y) : std::fabs(to.x - from.x);
        if (along < 4.f) continue;
        const float score = along + across * 2.5f;
        if (score < bestScore) { bestScore = score; best = i; }
      }
      if (best >= 0) sCtlFocus = best;
      else if (dx < 0) sZone = 0;  // nothing further left: back to the sidebar
    }
    if (nav.accept) items[sCtlFocus].act();
  }
  (void)h;
}

int custom_pack_count() {
  int count = 0;
  const std::string dir = gUserDir + "/mods/zz.custom-textures/textures";
  if (char** names = SDL_GlobDirectory(dir.c_str(), nullptr, 0, &count)) SDL_free(names);
  return count;
}
void build_mods() {
  auto& rows = sList.rows;
  sList.twoColumns = false;
  rows.push_back(row_header("LOOK"));
  if (mod_present("com.marcelus.hd-textures"))
    rows.push_back(hinted(row_cfg("HD Textures", "hd_tex", 1, kOffOn), "The StarFox HD texture pack. Sharper characters, world and menus."));
  else rows.push_back(row_note("HD texture pack not installed (userdata/mods/com.marcelus.hd-textures)."));
  if (mod_present("dev.foxhollow.reflections"))
    rows.push_back(hinted(row_cfg("Water Reflections", "refl_on", 1, kOffOn),
                          "Real reflections on water, ice and polished floors. Quality and strength are in the in-game menu."));
  rows.push_back(row_header("CUSTOM TEXTURE PACK"));
  const bool pack = mod_present("zz.custom-textures");
  if (pack) {
    rows.push_back(hinted(row_cfg("Custom Texture Pack", "custom_tex", 1, kOffOn),
                          std::to_string(custom_pack_count()) + " textures. Loads on top of the HD pack."));
    rows.push_back(row_action("Remove Custom Pack", "Remove", [](int) {
      confirm_open("REMOVE CUSTOM PACK", "The imported texture pack is deleted from Thornhollow. Your zip file is not touched.",
                   "Remove", false, [] {
                     custom_pack_remove();
                     toast("Custom texture pack removed");
                     sDirty = true;
                   });
    }));
  }
  {
    Row r = row_action(pack ? "Replace With Another Pack" : "Import a Texture Pack", "Choose .zip", [](int) {
      dialog_open("Choose a texture pack", "Texture pack (zip)", "zip", [](std::string path) {
        int count = 0;
        const std::string problem = custom_pack_import(path, &count);
        toast(problem.empty() ? "Imported " + std::to_string(count) + " textures" : problem, 3.5);
        sDirty = true;
      });
    });
    r.hint = "Any zip of Dolphin-style textures (tex1_*.png or .dds). Folders inside the zip don't matter.";
    r.accent = true;
    rows.push_back(r);
  }
  rows.push_back(row_header("GAMEPLAY"));
  rows.push_back(hinted(row_cfg("Extra Options", "extra_options", 1, kOffOn),
                        "Adds the Camera, Character, Cheats, Mods and Trophies tabs to the in-game menu, plus the 360\xC2\xB0 free camera."));
  if (mod_present("com.derneonleon.better-aiming"))
    rows.push_back(hinted(row_choice("Better Aiming", kOffOn, mod_enabled("com.derneonleon.better-aiming") ? 1 : 0,
                                     [](int v) { mod_set_enabled("com.derneonleon.better-aiming", v == 1); }),
                          "Modern free aiming for the staff, binoculars and flight. Adds an Aiming tab to the in-game menu."));
  rows.push_back(hinted(row_cfg("Hold-A Auto-Mash", "hold_a", 0, kOffOn),
                        "Hold A instead of mashing it for tests of strength and other button-mash moments."));
}
void build_stats() {
  auto& rows = sList.rows;
  sList.twoColumns = true;
  rows.push_back(row_note("Pick what the small overlay shows while you play. You can change these in the in-game menu too."));
  rows.push_back(row_header("SHOW"));
  rows.push_back(row_cfg("FPS Counter", "show_fps", 0, kOffOn));
  rows.push_back(row_cfg("Frame Time", "show_ft", 0, kOffOn));
  rows.push_back(row_cfg("GPU Load & Clock", "show_gpu", 0, kOffOn));
  rows.push_back(row_cfg("CPU Load", "show_cpu", 0, kOffOn));
  rows.push_back(row_cfg("Temperature", "show_temp", 0, kOffOn));
  rows.push_back(row_cfg("RAM Usage", "show_ram", 0, kOffOn));
  rows.push_back(row_cfg("Battery (Laptops, Handhelds)", "show_bat", 0, kOffOn));
  rows.push_back(row_header("LAYOUT"));
  rows.push_back(row_cfg("Overlay Position", "stat_pos", 0, {"Top-Left", "Top-Right", "Bottom-Left", "Bottom-Right"}));
  rows.push_back(row_cfg("Overlay Size", "stat_size", 1, {"Compact", "Medium", "Large"}));
}
std::string stamp_now(const char* fmt) {
  const std::time_t t = std::time(nullptr);
  char b[48] = "now";
  if (const std::tm* tm = std::localtime(&t)) std::strftime(b, sizeof(b), fmt, tm);
  return b;
}
int quicksave_count() {
  int n = 0;
  for (int i = 1; i <= 3; ++i) n += file_exists(gUserDir + "/quicksave_slot" + std::to_string(i) + ".bin") ? 1 : 0;
  return n;
}
void build_saves() {
  auto& rows = sList.rows;
  sList.twoColumns = false;
  const bool card = file_exists(gUserDir + "/MemoryCardA.USA.raw");
  rows.push_back(row_header("YOUR SAVES"));
  rows.push_back(row_note(card ? "Memory card found  \xC2\xB7  " + std::to_string(quicksave_count()) + " quick save(s)  \xC2\xB7  trophies included in backups"
                               : "No saves yet. Start the game and save, or restore a backup below."));
  {
    Row r = row_action("Back Up Saves", "Save .zip", [](int) {
      dialog_save("Back up saves", "Thornhollow backup (zip)", "zip", "Thornhollow-saves_" + stamp_now("%Y-%m-%d") + ".zip",
                  [](std::string path) {
                    if (path.size() < 4 || SDL_strcasecmp(path.c_str() + path.size() - 4, ".zip") != 0) path += ".zip";
                    const std::string problem = saves_export(path);
                    toast(problem.empty() ? "Saves backed up" : problem, 3.5);
                  });
    });
    r.hint = "Memory card, quick saves and trophies in one zip. The same file works in the Android version.";
    r.accent = true;
    rows.push_back(r);
  }
  {
    Row r = row_action("Restore Saves", "Choose .zip", [](int) {
      dialog_open("Restore saves", "Thornhollow backup (zip)", "zip", [](std::string path) {
        confirm_open("RESTORE SAVES",
                     "This replaces the saves on this PC with the ones in the backup.\n\nYour current saves are copied to "
                     "userdata/backups first, so nothing is lost.",
                     "Restore", false, [path] {
                       const std::string problem = saves_import(path);
                       toast(problem.empty() ? "Saves restored" : problem, 3.5);
                       sDirty = true;
                     });
      });
    });
    r.hint = "Bring in a backup made here or on your phone. Current saves are backed up automatically first.";
    rows.push_back(r);
  }
  rows.push_back(row_header("FOLDERS"));
  rows.push_back(row_action("Open Save Folder", "Open", [](int) { open_folder(gUserDir); }));
  rows.push_back(row_action("Open Photo Mode Pictures", "Open", [](int) { open_folder(photos_folder()); }));
}
// The patch notes, for people who update from the launcher and never see GitHub. Newest first; keep three versions.
void set_page(int page);
void build_news() {
  auto& rows = sList.rows;
  sList.twoColumns = false;
  sList.rowScale = 1.12f;
  Row go = row_action("Continue", "To the Play Page", [](int) { set_page(0); });
  go.accent = true;
  rows.push_back(go);
  const auto line = [&](const char* text) { rows.push_back(row_note(std::string("\xC2\xB7  ") + text)); };
  if (update_state() == UpAvailable || update_state() == UpFailed) {
    rows.push_back(row_header("NEW VERSION " + update_version() + ": UPDATE WITH THE BUTTON ON THE PLAY PAGE"));
    const std::string notes = update_notes();
    size_t pos = 0;
    while (pos < notes.size()) {
      size_t end = notes.find('\n', pos);
      if (end == std::string::npos) end = notes.size();
      const std::string l = notes.substr(pos, end - pos);
      if (!l.empty()) rows.push_back(l[0] == '#' ? row_header(l.substr(1)) : row_note("\xC2\xB7  " + l));
      pos = end + 1;
    }
  }
  rows.push_back(row_header("1.3.1"));
  line("Esc now pauses the game, like in other PC games. Enter opens the Thornhollow menu.");
  line("F5 quick saves and F9 quick loads. F9 loads right away without asking. You can change both on the Controls page.");
  line("Right click is now only the shield. It no longer puts the staff away; Q does that.");
  line("Fixed the game running a little too fast at times above 60 FPS. It was easy to see in Krystal's first Krazoa test.");
  line("Fixed tails that could twitch for a moment while you moved around, above 60 FPS.");
  rows.push_back(row_header("1.3.0: THE TROPHY UPDATE"));
  line("30 new trophies, 64 in total, with a Platinum for unlocking all the others.");
  line("New Trophies page in the launcher. It shows what you have, how to get the rest and how far along you are.");
  line("New trophy pop-up. Pick a trophy you've unlocked to see it again.");
  line("Trophies don't unlock while cheats are on. If your save already earned some of the new ones, they unlock when you load it.");
  rows.push_back(row_header("1.2.0: THE MOUSE AND KEYBOARD UPDATE"));
  line("Fixed keys that did two things at once. Space dodged and also swung the staff, Q also opened first-person view, and more. Every key now has one job.");
  line("Choose your own keys on the Controls page, or in the menu while you play. Pick one that's already in use and it offers to swap them.");
  line("The mouse now moves the camera and aims smoothly, like in a modern PC game.");
  line("The whole item menu works from the mouse: wheel to pick, left click to use, side buttons to change page, right click to close.");
  line("Many keys have moved. The new ones are all on the Controls page.");
  line("Fixed the Earthquake shockwave, the screen shake and the disguise sparkles, which could be missing. This helps controller players too.");
}
void rebuild() {
  sDirty = false;
  sList.rowScale = 1.f;
  sList.rows.clear();
  switch (sPage) {
  case 1: build_graphics(); break;
  case 3: build_mods(); break;
  case 4: build_stats(); break;
  case 5: build_saves(); break;
  case kTrophyPage: sList.twoColumns = true; trophy_rows(sList.rows, false); break;
  case kNewsPage: build_news(); break;
  default: break;
  }
  sList.fix_focus();
}
void set_page(int page) {
  page = ((page % kPageCount) + kPageCount) % kPageCount;
  if (page == sPage) return;
  sPage = page;
  sPageAt = now_sec();
  sList.reset();
  sDirty = true;
}

// ---------------------------------------------------------------- drawing
bool mouse_moving() {
  const ImVec2 d = ImGui::GetIO().MouseDelta;
  return d.x != 0.f || d.y != 0.f;
}
std::string count_text(int n, const char* one) { return std::to_string(n) + " " + one + (n == 1 ? "" : "s"); }

// Focus: 0 = the big button, 1 = Change Disc beside it, 2..4 = the links at the bottom.
void play_activate(int item) {
  switch (item) {
  case 0: if (sDiscProblem.empty()) request_launch(); else pick_disc(); break;
  case 1: pick_disc(); break;
  case 2: open_folder(photos_folder()); break;
  case 3: open_folder(gUserDir); break;
  case 5: update_start(); break;
  default: SDL_OpenURL("https://github.com/JAYHUD7/thornhollow/issues"); break;
  }
}

void draw_play(const Nav& nav, float x, float y, float u, bool active) {
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  const bool ready = sDiscProblem.empty(), blocked = modal_active();
  if (!ready && sPlayFocus == 1) sPlayFocus = 0;  // without a disc the big button is the one that picks it
  const auto hovered = [&](int index, ImVec2 a, ImVec2 b) {
    const bool in = !blocked && mouse_in(a, b);
    if (in && mouse_moving()) { sPlayFocus = index; sZone = 1; }
    return in;
  };
  int run = -1;

  text_at(dl, 24.f * u, ImVec2(x, y), gTheme.value, "STAR FOX ADVENTURES", false);
  text_at(dl, 92.f * u, ImVec2(x - 4.f * u, y + 30.f * u), col(255, 255, 255), ready ? "Ready to play" : "Pick your disc", false);

  // ---- the big button, and Change Disc next to it
  const float by = y + 170.f * u, bh = 88.f * u, rad = 14.f * u;
  {
    const std::string label = ready ? "PLAY" : "SELECT DISC";
    const float size = 40.f * u, lw = text_w(size, label), icon = ready ? 50.f * u : 0.f;
    const ImVec2 a(x, by), b(x + std::max(300.f * u, lw + icon + 96.f * u), by + bh);
    const bool hot = hovered(0, a, b), focus = active && sPlayFocus == 0;
    dl->AddRectFilled(a, b, hot || focus ? col(250, 208, 122) : gTheme.value, rad);
    if (focus) dl->AddRect(ImVec2(a.x - 5.f * u, a.y - 5.f * u), ImVec2(b.x + 5.f * u, b.y + 5.f * u), col(255, 255, 255, 210), rad + 5.f * u, 0, 2.5f * u);
    const float cy = (a.y + b.y) * 0.5f, lx = (a.x + b.x - lw - icon) * 0.5f;
    if (ready) dl->AddTriangleFilled(ImVec2(lx, cy - 18.f * u), ImVec2(lx, cy + 18.f * u), ImVec2(lx + 30.f * u, cy), kInk);
    text_at(dl, size, ImVec2(lx + icon, cy - size * 0.5f), kInk, label, false);
    if (hot && mouse_clicked()) run = 0;
    if (ready) {
      const ImVec2 ca(b.x + 18.f * u, by), cb(b.x + 228.f * u, by + bh);
      const bool chot = hovered(1, ca, cb), cfocus = active && sPlayFocus == 1;
      dl->AddRectFilled(ca, cb, col(255, 255, 255, chot || cfocus ? 30 : 14), rad);
      if (cfocus) dl->AddRect(ca, cb, gTheme.value, rad, 0, 2.f * u);
      const float cs = 23.f * u;
      text_at(dl, cs, ImVec2((ca.x + cb.x - text_w(cs, "Change Disc")) * 0.5f, cy - cs * 0.5f), gTheme.text, "Change Disc", false);
      if (chot && mouse_clicked()) run = 1;
    }
  }
  {
    const float ty = by + bh + 26.f * u;
    const std::string line = ready ? sDiscName + "  \xC2\xB7  " + sDiscSize
                             : sDisc.empty() ? "Thornhollow plays your own copy: an .iso or .rvz of the USA GameCube disc"
                                             : sDiscName + "  \xC2\xB7  " + sDiscProblem;
    dl->AddCircleFilled(ImVec2(x + 7.f * u, ty + 10.f * u), 5.f * u, ready ? gTheme.accent : gTheme.warn, 16);
    dl->AddText(font(), 20.f * u, ImVec2(x + 24.f * u, ty), ready || sDisc.empty() ? gTheme.textDim : gTheme.warn, line.c_str(), nullptr, 580.f * u);
  }

  // ---- three quiet facts
  const float fy = y + 400.f * u, colW = 230.f * u;
  const unsigned long long mask = trophies_mask();
  const int trophies = trophies_got(mask);
  int mods = 0;
  std::string modText;
  const auto add_mod = [&](bool on, const char* name) {
    if (!on) return;
    ++mods;
    if (!modText.empty()) modText += ", ";
    modText += name;
  };
  add_mod(mod_present("com.marcelus.hd-textures") && cfg("hd_tex", 1), "HD Textures");
  add_mod(mod_present("dev.foxhollow.reflections") && cfg("refl_on", 1), "Reflections");
  add_mod(mod_enabled("com.derneonleon.better-aiming"), "Better Aiming");
  add_mod(mod_present("zz.custom-textures") && cfg("custom_tex", 1), "Custom Pack");
  const bool card = file_exists(gUserDir + "/MemoryCardA.USA.raw");
  const auto fact = [&](int i, const char* head, const std::string& big, const std::string& small) {
    const float fx = x + i * colW;
    text_at(dl, 16.f * u, ImVec2(fx, fy), gTheme.textDim, head, false);
    text_at(dl, 25.f * u, ImVec2(fx, fy + 24.f * u), gTheme.text, big, false);
    if (!small.empty()) dl->AddText(font(), 17.f * u, ImVec2(fx, fy + 58.f * u), gTheme.textDim, small.c_str(), nullptr, colW - 30.f * u);
  };
  fact(0, "SAVES", !gCardReady ? "Can't save here" : card ? "Memory card ready" : "New game", count_text(quicksave_count(), "quick save"));
  fact(1, "TROPHIES", std::to_string(trophies) + " / " + std::to_string(kTrophyCount), "");
  fact(2, "MODS", std::to_string(mods) + " on", modText);
  {
    const ImVec2 a(x + colW, fy + 66.f * u), b(a.x + 150.f * u, a.y + 5.f * u);
    dl->AddRectFilled(a, b, col(255, 255, 255, 30), 2.5f * u);
    if (trophies > 0) dl->AddRectFilled(a, ImVec2(a.x + (b.x - a.x) * trophies / static_cast<float>(kTrophyCount), b.y), gTheme.value, 2.5f * u);
  }

  // ---- links
  static const char* const kLinks[] = {"Photos", "Data Folder", "Report a Bug"};
  float lx = x;
  for (int i = 0; i < 3; ++i) {
    const float size = 20.f * u, lw = text_w(size, kLinks[i]), ly = y + 560.f * u;
    const bool hot = hovered(2 + i, ImVec2(lx - 14.f * u, ly - 10.f * u), ImVec2(lx + lw + 14.f * u, ly + size + 12.f * u));
    const bool focus = active && sPlayFocus == 2 + i;
    text_at(dl, size, ImVec2(lx, ly), hot || focus ? gTheme.text : gTheme.textDim, kLinks[i], false);
    if (hot || focus) dl->AddRectFilled(ImVec2(lx, ly + size + 5.f * u), ImVec2(lx + lw, ly + size + 7.f * u), gTheme.value);
    if (hot && mouse_clicked()) run = 2 + i;
    lx += lw + 40.f * u;
  }

  // ---- a newer version on GitHub: one button that downloads it, swaps the files and starts again
  const int up = update_state();
  const bool upButton = up == UpAvailable || up == UpFailed;
  if (!upButton && sPlayFocus == 5) sPlayFocus = 0;
  if (up == UpReady && !blocked) {
    if (update_install()) sQuit = true;
  }
  if (upButton || up == UpDownloading || up == UpUnpacking) {
    const float uy = y + 620.f * u, uh = 54.f * u, us = 22.f * u;
    std::string label;
    if (up == UpAvailable) label = "Update to " + update_version() + "   \xC2\xB7   " + std::to_string((update_bytes() + 1048575) / 1048576) + " MB";
    else if (up == UpFailed) label = "Try the update again";
    else if (up == UpDownloading) label = "Downloading update   " + std::to_string(update_percent()) + "%";
    else label = "Installing update...";
    const ImVec2 a(x, uy), b(x + std::max(340.f * u, text_w(us, label) + 56.f * u), uy + uh);
    const bool hot = upButton && hovered(5, a, b), focus = upButton && active && sPlayFocus == 5;
    dl->AddRectFilled(a, b, col(255, 255, 255, hot || focus ? 34 : 16), 10.f * u);
    if (up == UpDownloading) dl->AddRectFilled(a, ImVec2(a.x + (b.x - a.x) * update_percent() / 100.f, b.y), with_alpha(gTheme.accent, 110), 10.f * u);
    dl->AddRect(a, b, focus ? col(255, 255, 255) : gTheme.accent, 10.f * u, 0, 2.f * u);
    text_at(dl, us, ImVec2((a.x + b.x - text_w(us, label)) * 0.5f, uy + (uh - us) * 0.5f), gTheme.text, label, false);
    if (up == UpFailed) text_at(dl, 18.f * u, ImVec2(b.x + 20.f * u, uy + 18.f * u), gTheme.warn, "Update stopped: " + update_error(), false);
    if (hot && mouse_clicked()) run = 5;
  }

  // ---- keyboard / pad
  if (active && !blocked) {
    if (nav.down && sPlayFocus >= 2 && upButton) sPlayFocus = 5;
    else if (nav.up && sPlayFocus == 5) sPlayFocus = 2;
    else if (sPlayFocus == 5 && nav.left) sZone = 0;
    else if (nav.down && sPlayFocus < 2) sPlayFocus = 2;
    else if (nav.up && sPlayFocus >= 2) sPlayFocus = 0;
    else if (nav.right) {
      if (sPlayFocus == 0 && ready) sPlayFocus = 1;
      else if (sPlayFocus >= 2 && sPlayFocus < 4) ++sPlayFocus;
    } else if (nav.left) {
      if (sPlayFocus == 0 || sPlayFocus == 2) sZone = 0;
      else --sPlayFocus;
    }
    if (nav.accept) run = sPlayFocus;
  }
  if (run >= 0) play_activate(run);
}

void draw_launcher(const Nav& nav) {
  ImGuiIO& io = ImGui::GetIO();
  const float W = io.DisplaySize.x, H = io.DisplaySize.y;
  const float u = std::min(H / 1080.f, W / 1920.f);
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  const float t = static_cast<float>(now_sec() - sOpenedAt);

  // ---- backdrop and the emblem
  dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), col(5, 10, 15));
  if (sBg.tex) image_cover(dl, sBg, ImVec2(0, 0), ImVec2(W, H), col(255, 255, 255));
  const float logoTo = sPage == 0 ? 1.f : 0.09f;
  sLogoAlpha = sLogoAlpha < 0.f ? logoTo : sLogoAlpha + (logoTo - sLogoAlpha) * std::min(1.f, io.DeltaTime * 9.f);
  if (sLogo.tex) {
    const ImVec2 c(std::max(W * 0.735f, 1411.f * u), H * 0.47f);
    const float r = 360.f * u;
    dl->AddImage(sLogo.tex, ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), ImVec2(0, 0), ImVec2(1, 1),
                 col(255, 255, 255, static_cast<int>(255.f * sLogoAlpha + 0.5f)));
  }

  // ---- sidebar
  const float sx = 64.f * u, sideW = 340.f * u;
  text_at(dl, 30.f * u, ImVec2(sx, 62.f * u), gTheme.text, "THORN", false);
  text_at(dl, 30.f * u, ImVec2(sx + text_w(30.f * u, "THORN"), 62.f * u), gTheme.value, "HOLLOW", false);
  const bool blocked = modal_active() || sList.dropRow >= 0;
  const float navY = 190.f * u, itemH = 58.f * u;
  const float targetY = navY + sPage * itemH;
  sIndicatorY = sIndicatorY < 0 ? targetY : sIndicatorY + (targetY - sIndicatorY) * std::min(1.f, io.DeltaTime * 18.f);
  if (sZone == 0)
    dl->AddRectFilled(ImVec2(40.f * u, sIndicatorY + 4.f * u), ImVec2(sideW - 30.f * u, sIndicatorY + itemH - 4.f * u), col(255, 255, 255, 20), 10.f * u);
  dl->AddRectFilled(ImVec2(40.f * u, sIndicatorY + 17.f * u), ImVec2(44.f * u, sIndicatorY + itemH - 17.f * u), gTheme.value, 2.f * u);
  for (int i = 0; i < kPageCount; ++i) {
    const ImVec2 a(40.f * u, navY + i * itemH), b(sideW - 30.f * u, navY + (i + 1) * itemH);
    const bool hover = !blocked && mouse_in(a, b);
    text_at(dl, 26.f * u, ImVec2(sx, a.y + (itemH - 26.f * u) * 0.5f), i == sPage || hover ? gTheme.text : gTheme.textDim, kPages[i], false);
    if (hover && mouse_clicked()) { set_page(i); sZone = i == 0 ? 1 : 0; }
  }
  {
    const float qy = H - 80.f * u;
    const bool hover = !blocked && mouse_in(ImVec2(40.f * u, qy - 14.f * u), ImVec2(sideW - 30.f * u, qy + 36.f * u));
    text_at(dl, 22.f * u, ImVec2(sx, qy), hover ? col(255, 160, 140) : gTheme.textDim, "Quit", false);
    if (hover && mouse_clicked()) sQuit = true;
  }

  // ---- page
  const float cx = 400.f * u, cw = W - cx - 80.f * u;
  const float slide = static_cast<float>(std::clamp((now_sec() - sPageAt) / 0.2, 0.0, 1.0));
  const float x = cx + (1.f - slide) * (1.f - slide) * 18.f * u;
  if (sPage == 0) {
    draw_play(nav, x, H * 0.5f - 240.f * u, u, sZone == 1);
  } else {
    text_at(dl, 54.f * u, ImVec2(x - 2.f * u, 56.f * u), col(255, 255, 255), kPages[sPage], false);
    text_at(dl, 21.f * u, ImVec2(x, 122.f * u), gTheme.textDim, kPageSub[sPage], false);
    if (sPage == 2) {
      draw_controls(nav, x, 180.f * u, std::min(cw, 1380.f * u), H - 270.f * u, u, sZone == 1);
    } else {
      if (sPage == kNewsPage) {
        static int sNewsState = -1;
        if (sNewsState != update_state()) { sNewsState = update_state(); sDirty = true; }
        if (sZone == 1 && !blocked) sList.scroll += (nav.down ? 90.f * u : 0.f) - (nav.up ? 90.f * u : 0.f);
        if (sZone == 1 && !blocked && nav.left) sZone = 0;
      }
      if (sDirty) rebuild();
      const float top = 172.f * u, bottom = H - 104.f * u, lw = std::min(cw, 1300.f * u);
      if (!blocked && mouse_moving() && mouse_in(ImVec2(cx - 20.f * u, top), ImVec2(cx + lw + 30.f * u, bottom))) sZone = 1;
      const int savedFocus = sList.focus;
      if (sZone != 1) sList.focus = -1;  // nothing highlighted while the sidebar has the focus
      sList.run(sZone == 1 ? nav : Nav{}, x, top, lw, bottom - top, u);
      if (sZone != 1) sList.focus = savedFocus;
      if (sList.edgeLeft) sZone = 0;
    }
  }

  // ---- footer: the keys on the left, controller and version on the right
  const float fy = H - 77.f * u;
  text_at(dl, 17.f * u, ImVec2(cx, fy), gTheme.textDim,
          gPad.connected ? "D-Pad  Move      A  Select      B  Back      LB / RB  Page      Start  Play"
                         : "Arrows  Move      Enter  Select      Esc  Back      Q / E  Page      F5  Play", false);
  {
    std::string right = gPad.connected ? gPad.name : "";
    if (right.size() > 34) right = right.substr(0, 32) + "...";
    if (!right.empty()) right += "   \xC2\xB7   ";
    right += std::string("Version ") + kVersion;
    text_at(dl, 17.f * u, ImVec2(W - 64.f * u - text_w(17.f * u, right), fy), gTheme.textDim, right, false);
  }
  if (sPage == 0) {  // NVIDIA's licence asks for this on the start screen
    const std::string credit = "Uses NVIDIA DLSS. NVIDIA RTX\xE2\x84\xA2 is a trademark of NVIDIA Corporation.   \xC2\xB7   Uses AMD FidelityFX Super Resolution.";
    text_at(dl, 15.f * u, ImVec2(cx, fy + 27.f * u), gTheme.textDim, credit, false);
  }

  modal_run(nav, u);
  draw_toast(u);
  draw_achievement(u);

  // ---- fades
  if (t < 0.35f) dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), col(0, 0, 0, static_cast<int>(255 * (1.f - t / 0.35f))));
  if (sLaunch) {
    const float f = static_cast<float>(std::clamp((now_sec() - sLaunchAt) / 0.3, 0.0, 1.0));
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), col(0, 0, 0, static_cast<int>(255 * f)));
  }
}

void launcher_input(const Nav& nav) {
  if (modal_active() || sLaunch) return;
  if (sList.dropRow >= 0 && sPage != 0) return;
  if (nav.tabPrev) set_page(sPage - 1);
  if (nav.tabNext) set_page(sPage + 1);
  if (pad_hit(SDL_GAMEPAD_BUTTON_START) || key_hit(SDL_SCANCODE_F5)) { request_launch(); return; }
  if (sZone == 0) {
    if (nav.up) set_page(sPage - 1);
    if (nav.down) set_page(sPage + 1);
    if (nav.right || nav.accept) {
      sZone = 1;
      if (sPage == 0) sPlayFocus = 0;
    }
    if (nav.back && sPage != 0) set_page(0);
  } else if (nav.back) {
    sZone = 0;
  }
}

void test_tick() {
  std::string c;
  if (!test_next(c)) return;
  int b = 0;
  if (c.compare(0, 5, "page ") == 0) { std::sscanf(c.c_str() + 5, "%d", &b); set_page(b); sZone = 1; }
  else if (c.compare(0, 5, "zone ") == 0) { std::sscanf(c.c_str() + 5, "%d", &b); sZone = b; }
  else if (c == "launch") request_launch();
  else if (c == "quit") sQuit = true;
  else {
    if (sDirty) rebuild();
    test_apply_list(sList, c);
  }
}

bool wants_launcher(int argc) {
  const char* skip = std::getenv("FOXHOLLOW_SKIP_LAUNCHER");
  if (skip != nullptr && skip[0] == '1') return false;
  if (argc > 1) return false;  // a disc was dropped on the exe or given on the command line
  if (cfg("show_launcher", 1) != 0) return true;
  const SDL_Keymod mods = SDL_GetModState();
  if (mods & SDL_KMOD_SHIFT) return true;
  return !disc_problem(disc_path()).empty();  // nothing to play yet: the launcher is where you pick the disc
}
} // namespace

bool launcher_active() { return sActive; }
} // namespace fhpc

using namespace fhpc;

// Waits until every shader the game is known to need has been built, so nothing pops in or flickers while the
// first frames are drawn. DLSS/FSR need their own set, built the first time one of them is on (also when that happens
// in the middle of a game: fhPcShaderCheck). With the caches warm this takes well under a second. Returns 0 if the window was closed.
extern "C" void aurora_fh_prune_gpu_cache(void);
static std::string shader_marker(int api, bool upscaler) {
  static const char* const kApi[] = {"auto", "d3d12", "vulkan", "d3d11"};
  return gUserDir + "/cache/shaders_ready_" + kApi[api] + (upscaler ? "_upscaler" : "") + ".ok";
}
extern "C" int fhPcWaitShaders(void) {
  const AuroraStats* st = aurora_get_stats();
  const int api = clampi(cfg("renderer", 0), 0, 3);
  apply_scale();  // turns the upscaler on, if it is wanted, so the frame below asks for its shaders
  const bool upscaler = upscaler_kind() != 0;
  const std::string marker = shader_marker(api, upscaler);
  if (upscaler && st != nullptr && aurora_begin_frame()) aurora_end_frame();
  std::fprintf(stderr, "[foxhollow] shaders still to build at start: %u\n", st ? st->queuedPipelines : 0u);
  if (st == nullptr || st->queuedPipelines == 0) return 1;
  // The full build is only waited for once per graphics API. After that the GPU's shader cache is warm: the list is
  // rebuilt quietly in the background and a shader that is needed sooner is finished on the spot.
  if (file_size(marker) >= 0) return 1;
  // Another graphics API than last time, or the first start: the old shaders are of no use any more.
  bool otherSet = false;
  for (int i = 0; i < 2; ++i) otherSet = otherSet || file_size(shader_marker(api, i != 0)) >= 0;
  if (!otherSet) aurora_fh_prune_gpu_cache();
  const uint32_t total = st->queuedPipelines;
  const ThemeScope theme;
  const double from = now_sec();
  sActive = true;  // keeps input away from the game while this is on screen
  while (st->queuedPipelines > 0) {
    for (const AuroraEvent* event = aurora_update(); event != nullptr && event->type != AURORA_NONE; ++event) {
      if (event->type == AURORA_EXIT) { sActive = false; return 0; }
    }
    if (fhQuitRequested()) { sActive = false; return 0; }
    if (aurora_begin_frame()) {
      ImGuiIO& io = ImGui::GetIO();
      const float W = io.DisplaySize.x, H = io.DisplaySize.y, u = std::min(H / 1080.f, W / 1920.f);
      ImDrawList* dl = ImGui::GetForegroundDrawList();
      dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), col(3, 7, 9));
      if (now_sec() - from > 0.25) {
        const uint32_t left = st->queuedPipelines;
        const float done = total > 0 ? 1.f - std::min(1.f, static_cast<float>(left) / total) : 1.f;
        const std::string title = "Preparing shaders";
        text_at(dl, 44.f * u, ImVec2((W - text_w(44.f * u, title)) * 0.5f, H * 0.5f - 70.f * u), col(255, 255, 255), title);
        const std::string sub = std::to_string(total - std::min(total, left)) + " / " + std::to_string(total) +
                                "   \xC2\xB7   only slow the first time";
        text_at(dl, 22.f * u, ImVec2((W - text_w(22.f * u, sub)) * 0.5f, H * 0.5f - 4.f * u), gTheme.textDim, sub);
        const ImVec2 a(W * 0.3f, H * 0.5f + 48.f * u), b(W * 0.7f, H * 0.5f + 60.f * u);
        dl->AddRectFilled(a, b, col(255, 255, 255, 28), 6.f * u);
        dl->AddRectFilled(a, ImVec2(a.x + (b.x - a.x) * done, b.y), gTheme.value, 6.f * u);
      }
      aurora_end_frame();
    }
    SDL_Delay(8);
  }
  sActive = false;
  aurora::input::reconcile();
  for (int other = 0; other < 4; ++other) {  // the GPU cache keeps one API's shaders
    if (other == api) continue;
    std::remove(shader_marker(other, false).c_str());
    std::remove(shader_marker(other, true).c_str());
  }
  if (FILE* f = std::fopen(marker.c_str(), "wb")) { std::fputc('1', f); std::fclose(f); }
  return 1;
}

// Between two game frames: DLSS or FSR was just switched on for the first time, so build its shaders now, behind the
// progress screen, instead of one hitch at a time during play. Returns 0 if the window was closed.
extern "C" int fhPcShaderCheck(void) {
  static int sLast = -1;
  const int on = upscaler_kind() != 0 ? 1 : 0;
  const bool turnedOn = sLast == 0 && on == 1;
  sLast = on;
  if (!turnedOn || file_size(shader_marker(clampi(cfg("renderer", 0), 0, 3), true)) >= 0) return 1;
  return fhPcWaitShaders();
}

// 1 when the launcher will be shown, so the window starts windowed instead of going fullscreen first.
extern "C" int fhPcWantsLauncher(int argc) {
  sStartRenderer = cfg("renderer", 0);
  sStartMsaa = cfg("msaa", 0);
  return wants_launcher(argc) ? 1 : 0;
}

// Runs the launcher. Returns 1 to start the game, 0 to quit.
extern "C" int fhPcLauncherRun(int argc, char** argv) {
  if (!wants_launcher(argc)) return 1;
  const ThemeScope theme;
  sActive = true;
  sOpenedAt = sPageAt = now_sec();
  aurora::input::reconcile();
  sBg = image_load(gBaseDir + "assets/launcher_bg.png");
  sLogo = image_load(gBaseDir + "assets/logo.png");
  refresh_disc();
  if (cfg_str("news_seen", "") != kVersion) {  // the first start after an update opens on the patch notes
    if (!sDisc.empty()) { sPage = kNewsPage; sZone = 1; sDirty = true; }
    cfg_set_str("news_seen", kVersion);
  }
  update_check();
  const Uint64 framePeriod = 1000000000ull / 60;
  Uint64 nextFrame = SDL_GetTicksNS();
  bool go = false;
  while (!go) {
    for (const AuroraEvent* event = aurora_update(); event != nullptr && event->type != AURORA_NONE; ++event) {
      if (event->type == AURORA_EXIT) sQuit = true;
    }
    if (fhQuitRequested() || sQuit) {
      sActive = false;
      return 0;
    }
    if (aurora_begin_frame()) {
      poll_input();
      dialog_pump();
      test_tick();
      if (key_hit(SDL_SCANCODE_F11)) {
        if (SDL_Window* w = aurora_get_window()) SDL_SetWindowFullscreen(w, !(SDL_GetWindowFlags(w) & SDL_WINDOW_FULLSCREEN));
      }
      const Nav nav = read_nav();
      launcher_input(nav);
      draw_launcher(nav);
      aurora_end_frame();
    }
    if (sLaunch && now_sec() - sLaunchAt > 0.34) go = true;
    nextFrame += framePeriod;
    const Uint64 now = SDL_GetTicksNS();
    if (now < nextFrame) SDL_DelayPrecise(nextFrame - now);
    else nextFrame = now;
  }
  sActive = false;
  apply_env(false);
  fhConfigReload();
  if (cfg("renderer", 0) != sStartRenderer) {
    // The graphics API and MSAA are fixed once the window exists: start again with the new ones.
    env_export_ours();
#ifdef _WIN32
    _putenv_s("FOXHOLLOW_SKIP_LAUNCHER", "1");
#else
    setenv("FOXHOLLOW_SKIP_LAUNCHER", "1", 1);
#endif
    std::vector<const char*> args;
    for (int i = 0; i < argc; ++i) args.push_back(argv[i]);
    args.push_back(nullptr);
    if (SDL_Process* p = SDL_CreateProcess(args.data(), false)) {
      SDL_DestroyProcess(p);
      return 0;
    }
    toast("Couldn't restart for the new graphics setting. It applies next time.", 4.0);
  }
  if (SDL_Window* w = aurora_get_window()) SDL_SetWindowFullscreen(w, fhConfigFullscreen() != 0);
  aurora::input::reconcile();
  return 1;
}

#endif
