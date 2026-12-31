// Thornhollow PC layer: mouse and keyboard as first-class controls.
//
// The mouse is never turned into a stick: its raw movement goes straight to the camera and the aim (fhPcMouseLook /
// fhPcMouseAim), once per drawn frame, with no acceleration, smoothing or dead zone. Keys and mouse buttons are turned
// into pad buttons here, right when the game reads its pad, so a press is seen the same frame.
#ifndef __ANDROID__
#include "fhpc.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <dolphin/pad.h>

extern "C" {
extern float timeDelta;
int fhPcInputContext(void);  // game/src/dlls/engine/0/0.c
int fhConfigFreeCamera(void);
int fhConfigInvertArwingY(void);
int fhCMenuIsOpenNow(void);
int fhPcCMenuState(void);    // game/src/dlls/engine/0/0.c
int fhPcWheelPending(void);
}

namespace fhpc {
// Mouse buttons are stored as -(SDL button + 1): -2 left, -3 middle, -4 right, -5 / -6 the side buttons; -7 / -8 are the
// wheel. Every key the game listens to is in this list and on the launcher's page: nothing works behind its back.
const KeyBind kKeyBinds[] = {
    {"MainUp", "Forward", SDL_SCANCODE_W, SDL_SCANCODE_W, "Move forward. Also moves up in menus.", false},
    {"MainDown", "Back", SDL_SCANCODE_S, SDL_SCANCODE_S, "Move back. Also moves down in menus.", false},
    {"MainLeft", "Left", SDL_SCANCODE_A, SDL_SCANCODE_A, "Move left. Also moves left in menus.", false},
    {"MainRight", "Right", SDL_SCANCODE_D, SDL_SCANCODE_D, "Move right. Also moves right in menus.", false},
    {"CUp", "Camera Up", SDL_SCANCODE_UP, SDL_SCANCODE_UP, "Camera without the mouse (C-Stick). Also picks in the item menu.", false},
    {"CDown", "Camera Down", SDL_SCANCODE_DOWN, SDL_SCANCODE_DOWN, "Camera without the mouse (C-Stick). Also picks in the item menu.", false},
    {"CLeft", "Camera Left", SDL_SCANCODE_LEFT, SDL_SCANCODE_LEFT, "Camera without the mouse (C-Stick). Also turns the item menu's page.", false},
    {"CRight", "Camera Right", SDL_SCANCODE_RIGHT, SDL_SCANCODE_RIGHT, "Camera without the mouse (C-Stick). Also turns the item menu's page.", false},
    {"A", "Attack / Use / Talk", -2, -2, "The A button: swing the staff, talk, open, pick up. Also uses the chosen item and confirms in menus.", false},
    {"B", "Put Staff Away / Back", SDL_SCANCODE_Q, SDL_SCANCODE_Q, "The B button: put the staff away or drop what you carry. Also goes back in menus.", false},
    {"X", "Dodge / Roll", SDL_SCANCODE_SPACE, SDL_SCANCODE_SPACE, "The X button.", false},
    {"Y", "Quick Item", SDL_SCANCODE_F, SDL_SCANCODE_F, "The Y button: use the item or power you put on it.", false},
    {"Z", "First-Person View", SDL_SCANCODE_V, SDL_SCANCODE_V, "The Z button.", false},
    {"Start", "Pause", SDL_SCANCODE_ESCAPE, SDL_SCANCODE_ESCAPE, "The Start button: the game's own pause screen, and skips scenes that can be skipped.", false},
    {"L", "Lock On", SDL_SCANCODE_LSHIFT, SDL_SCANCODE_LSHIFT, "The L trigger: target an enemy, or put the camera behind you.", false},
    {"R", "Shield", -4, -4, "The R trigger. In the item menu, other menus and while aiming, this key goes back.", false},
    {"Up", "Map Zoom (D-Pad Up)", SDL_SCANCODE_1, SDL_SCANCODE_1, "D-Pad Up.", false},
    {"Down", "Map Zoom (D-Pad Down)", SDL_SCANCODE_2, SDL_SCANCODE_2, "D-Pad Down.", false},
    {"Left", "Previous Map View", SDL_SCANCODE_3, SDL_SCANCODE_3, "D-Pad Left: switches what the map corner shows.", false},
    {"Right", "Next Map View", SDL_SCANCODE_4, SDL_SCANCODE_4, "D-Pad Right: switches what the map corner shows.", false},
    {"CMenu", "Open Item Menu", SDL_SCANCODE_TAB, SDL_SCANCODE_TAB, "Opens the item menu. Pressed again, it turns the page.", false},
    {"Walk", "Walk (Hold)", SDL_SCANCODE_LCTRL, SDL_SCANCODE_LCTRL, "Hold it to walk instead of run.", false},
    {"ItemUp", "Previous Item", -7, -7, "Picks in the item menu, and opens it. Also zooms the first-person view.", false},
    {"ItemDown", "Next Item", -8, -8, "Picks in the item menu, and opens it. Also zooms the first-person view.", false},
    {"PageNext", "Next Page", -6, -3, "Items, powers, Tricky: the next page while the item menu is open.", false},
    {"PagePrev", "Previous Page", -5, SDL_SCANCODE_E, "Items, powers, Tricky: the page before while the item menu is open.", false},
    {"Menu", "Thornhollow Menu", SDL_SCANCODE_RETURN, SDL_SCANCODE_RETURN, "Opens this port's own menu: graphics, camera, controls, cheats, mods. Esc closes it.", true},
    {"QuickSave", "Quick Save", SDL_SCANCODE_F5, SDL_SCANCODE_F5, "Saves right where you stand. Works on foot, not in a cutscene. The memory card is not touched.", true},
    {"QuickLoad", "Quick Load", SDL_SCANCODE_F9, SDL_SCANCODE_F9, "Goes straight back to your quick save. Anything since then is lost.", true},
    {"Photo", "Photo Mode", SDL_SCANCODE_F2, SDL_SCANCODE_F2, "Opens and closes photo mode.", true},
    {"Cam360", "360\xC2\xB0 Camera On / Off", SDL_SCANCODE_F3, SDL_SCANCODE_F3, "For the controller. With Mouse Look on, the mouse always moves the camera.", true},
    {"Full", "Fullscreen", SDL_SCANCODE_F11, SDL_SCANCODE_F11, "Fullscreen or window.", true},
    {"Moon", "Moon Jump (Cheat)", SDL_SCANCODE_G, SDL_SCANCODE_G, "Hold it to rise. Only does something with the Moon Jump cheat on.", true},
};
const int kKeyBindCount = static_cast<int>(std::size(kKeyBinds));

namespace {
enum { kMainUp, kMainDown, kMainLeft, kMainRight, kCUp, kCDown, kCLeft, kCRight, kA, kB, kX, kY, kZ, kStart, kL, kR,
       kUp, kDown, kLeft, kRight, kCMenu, kWalk, kItemUp, kItemDown, kPageNext, kPagePrev, kMenu, kQuickSave, kQuickLoad, kPhoto, kCam360, kFull, kMoon,
       kBindCount };
static_assert(kBindCount == std::size(kKeyBinds));
enum { kCtxMenu = 1, kCtxAim = 2, kCtxArwing = 4, kCtxViewfinder = 8 };

constexpr int kCodes = SDL_SCANCODE_COUNT + 8;  // keys, then mouse buttons
int slot_of(int code) { return code > 0 ? code : (code < -1 && code >= -8 ? SDL_SCANCODE_COUNT - code - 1 : 0); }

int sMain[kBindCount];
bool sBindsReady = false;
bool sTap[kCodes] = {};   // pressed since the last read, even if already let go again
bool sBlock[kCodes] = {}; // held while a menu closed: ignored until let go
float sAccX = 0, sAccY = 0, sAccWheel = 0;
float sNotch = 0, sWheelKey[2] = {};  // the wheel used as a key for something else: up, down
bool sPrevItem[2] = {}, sPrevPage[2] = {};
float sDx = 0, sDy = 0;   // this frame's mouse movement
float sWheel = 0;
bool sKbActive = true, sEver = false, sMouseOn = false, sWasFocused = false;
float sStickX = 0, sStickY = 0, sFlyX = 0, sFlyY = 0;
float sCMenuPulse = 0;
int sPulseDir = 0;
bool sPrevCMenu = false;
int sPageWant = 0;         // item menu pages still to turn: + = next, - = previous
int sPrevMenuState = 0;
bool sPrevA = false;
float sUseWait = 0, sUsePulse = 0;  // a click made before the item menu was ready for it
unsigned sXBit = 0, sRBit = 0;
unsigned sFrame = 0;
const bool* sKeys = nullptr;
int sKeyCount = 0;
SDL_MouseButtonFlags sButtons = 0;

void load_binds() {
  sBindsReady = true;
  constexpr int kUnset = -999;
  if (cfg("keys_v", 1) < 2) {  // Enter was Pause up to 1.3.0; a saved copy of that default moves along to Esc
    cfg_set("keys_v", 2);
    if (cfg("key_Start", kUnset) == SDL_SCANCODE_RETURN) cfg_set("key_Start", SDL_SCANCODE_ESCAPE);
  }
  bool own[kBindCount];
  for (int i = 0; i < kBindCount; ++i) {
    const int v = cfg(std::string("key_") + kKeyBinds[i].name, kUnset);
    own[i] = v != kUnset;
    sMain[i] = own[i] ? v : kKeyBinds[i].def;
  }
  // A key the player chose for something always wins over a default.
  for (int i = 0; i < kBindCount; ++i) {
    if (own[i]) continue;
    for (int j = 0; j < kBindCount; ++j)
      if (own[j] && sMain[j] == sMain[i]) { sMain[i] = 0; break; }
  }
  for (int i = 0; i < kBindCount; ++i)  // a settings file edited by hand can still hold a key twice: the first one keeps it
    for (int j = 0; j < i; ++j)
      if (sMain[i] != 0 && sMain[j] == sMain[i]) { sMain[i] = 0; break; }
  // The menu always has a key: it is the way to everything else.
  for (int c : {SDL_SCANCODE_RETURN, SDL_SCANCODE_ESCAPE, SDL_SCANCODE_F1, SDL_SCANCODE_F10}) {
    if (sMain[kMenu] > 0) break;
    if (std::find(sMain, sMain + kBindCount, c) == sMain + kBindCount) sMain[kMenu] = c;
  }
}
bool raw_down(int code) {
  if (code > 0) return sKeys != nullptr && code < sKeyCount && sKeys[code];
  if (code == -7 || code == -8) return sWheelKey[-7 - code] > 0.f;
  if (code < -1) return (sButtons & SDL_BUTTON_MASK(-code - 1)) != 0;
  return false;
}
bool code_down(int code) {
  const int s = slot_of(code);
  if (s == 0) return false;
  if (sBlock[s]) return false;
  return raw_down(code) || sTap[s];
}
bool bind_down(int i) { return code_down(sMain[i]); }
void block_held() {
  for (int c = 1; c < SDL_SCANCODE_COUNT; ++c) if (raw_down(c)) sBlock[c] = true;
  for (int c = -2; c >= -6; --c) if (raw_down(c)) sBlock[slot_of(c)] = true;
}
void release_blocks() {
  for (int c = 1; c < SDL_SCANCODE_COUNT; ++c) if (sBlock[c] && !raw_down(c)) sBlock[c] = false;
  for (int c = -2; c >= -6; --c) if (sBlock[slot_of(c)] && !raw_down(c)) sBlock[slot_of(c)] = false;
}
bool pad_in_use() {
  if (!gPad.connected) return false;
  for (bool b : gPad.b) if (b) return true;
  auto big = [](float v) { return std::fabs(v) > 0.45f; };
  return big(gPad.lx) || big(gPad.ly) || big(gPad.rx) || big(gPad.ry) || gPad.lt > 0.3f || gPad.rt > 0.3f;
}
const float kSens[] = {0.25f, 0.4f, 0.55f, 0.7f, 0.85f, 1.f, 1.2f, 1.5f, 2.f, 2.5f, 3.f, 4.f};
float sens(const char* key) { return kSens[clampi(cfg(key, 5), 0, 11)]; }
constexpr float kRadPerCount = 0.0012f;  // about 0.07 degrees per mouse count at 1x
} // namespace

bool kbm_active() { return cfg("kb_on", 1) != 0 && sKbActive; }
void kbm_reload() { sBindsReady = false; }
std::vector<std::string> kbm_sens_options() {
  return {"0.25x", "0.4x", "0.55x", "0.7x", "0.85x", "1x", "1.2x", "1.5x", "2x", "2.5x", "3x", "4x"};
}
std::string kbm_code_name(int code) {
  switch (code) {
  case -2: return "Left Mouse";
  case -3: return "Middle Mouse";
  case -4: return "Right Mouse";
  case -5: return "Mouse 4";
  case -6: return "Mouse 5";
  case -7: return "Wheel Up";
  case -8: return "Wheel Down";
  default: break;
  }
  const char* n = "";
  if (code > 0) {  // letters by what is printed on this keyboard (AZERTY, QWERTZ), the rest by position
    const SDL_Keycode key = SDL_GetKeyFromScancode(static_cast<SDL_Scancode>(code), SDL_KMOD_NONE, false);
    n = key > 0x20 && key < 0x7F ? SDL_GetKeyName(key) : SDL_GetScancodeName(static_cast<SDL_Scancode>(code));
  }
  return n != nullptr && n[0] != '\0' ? n : "Not Set";
}
int any_mouse_hit() {
  static const ImGuiMouseButton order[] = {0, 2, 1, 3, 4};  // ImGui: left, right, middle -> SDL: left, middle, right
  for (int i = 0; i < 5; ++i) if (ImGui::IsMouseClicked(order[i])) return -2 - i;
  const float wheel = ImGui::GetIO().MouseWheel;
  return wheel > 0.f ? -7 : (wheel < 0.f ? -8 : 0);
}
int kbm_index(const char* name) {
  for (int i = 0; i < kKeyBindCount; ++i) if (std::strcmp(kKeyBinds[i].name, name) == 0) return i;
  return 0;
}
int kbm_code(int i) {
  if (!sBindsReady) load_binds();
  return sMain[clampi(i, 0, kBindCount - 1)];
}
std::string kbm_name(const char* bind) { return kbm_code_name(kbm_code(kbm_index(bind))); }
bool bind_hit(const char* name) {
  const int c = kbm_code(kbm_index(name));
  return c > 0 && key_hit(static_cast<SDL_Scancode>(c));
}
bool bind_held(const char* name) {
  const int c = kbm_code(kbm_index(name));
  return c > 0 && key_down(static_cast<SDL_Scancode>(c));
}
int kbm_layout() {
  bool plain = true, noSide = true;
  for (int i = 0; i < kKeyBindCount; ++i) {
    plain = plain && kbm_code(i) == kKeyBinds[i].def;
    noSide = noSide && kbm_code(i) == kKeyBinds[i].noSide;
  }
  return plain ? 0 : (noSide ? 1 : 2);
}
void kbm_set_layout(int which) {
  cfg_erase_prefix("key_");
  if (which == 1)
    for (int i = 0; i < kKeyBindCount; ++i) cfg_set(std::string("key_") + kKeyBinds[i].name, kKeyBinds[i].noSide);
  kbm_reload();
}
namespace {
void store_key(int i, int code) {
  cfg_set(std::string("key_") + kKeyBinds[i].name, code);
  kbm_reload();
}
} // namespace
void kbm_rebind(int i, std::function<void()> after) {
  capture_key(kKeyBinds[i].label, kKeyBinds[i].hint, [i, after](int result, int code) {
    if (result == 3) code = 0;
    else if (result != 1) return;
    if (code == 0 && i == kMenu) { toast("The menu needs a key"); return; }
    if (result == 1) {
      if (code == SDL_SCANCODE_LGUI || code == SDL_SCANCODE_RGUI || code == SDL_SCANCODE_PRINTSCREEN) {
        toast("Windows uses that key itself");
        return;
      }
      if (kKeyBinds[i].keyOnly && code < 0) { toast("This one needs a key on the keyboard"); return; }
      for (int j = 0; j < kKeyBindCount; ++j) {
        if (j == i || kbm_code(j) != code) continue;
        int old = kbm_code(i);  // the other action gets this one's key, so neither is lost and nothing is doubled
        if (kKeyBinds[j].keyOnly && old < 0) old = 0;
        if (j == kMenu && old == 0) { toast("Give the Thornhollow Menu another key first"); return; }
        confirm_open("KEY ALREADY USED",
                     kbm_code_name(code) + " is the key for \"" + kKeyBinds[j].label + "\". A key can only do one thing.  " +
                         (old != 0 ? std::string("Swap them? \"") + kKeyBinds[j].label + "\" gets " + kbm_code_name(old) + "."
                                   : std::string("Use it here? \"") + kKeyBinds[j].label + "\" will have no key until you give it one."),
                     old != 0 ? "Swap" : "Use It Here", false, [i, j, code, old, after] {
                       store_key(j, old);
                       store_key(i, code);
                       if (after) after();
                     });
        return;
      }
    }
    store_key(i, code);
    if (after) after();
  });
}
// Mouse and key events that no menu wanted. Called from the PC layer's input layer.
void kbm_event(const aurora::input::InputEvent& e) {
  using E = aurora::input::InputEvent;
  if (e.source.kind == aurora::input::InputSource::Kind::Mouse) {
    if (const auto* p = e.payload.get_if<E::PointerChanged>()) {
      if (p->phase == E::PointerChanged::Phase::Move) {
        sAccX += p->delta.x;
        sAccY += p->delta.y;
      } else if (p->phase == E::PointerChanged::Phase::Down && p->button >= 1 && p->button <= 5) {
        sTap[slot_of(-p->button - 1)] = true;
        sKbActive = true;
      }
    } else if (const auto* s = e.payload.get_if<E::Scroll>()) {
      sAccWheel -= s->delta.y;  // the layer counts down as positive, we count up as positive
      sKbActive = true;
    }
  } else if (const auto* k = e.payload.get_if<E::KeyChanged>()) {
    if (k->pressed && !k->repeat && k->scancode > 0 && k->scancode < SDL_SCANCODE_COUNT) {
      sTap[k->scancode] = true;
      sKbActive = true;
    }
  }
}
aurora::input::PointerMode kbm_pointer() {
  return sMouseOn ? aurora::input::PointerMode::Relative : aurora::input::PointerMode::AutoHide;
}
} // namespace fhpc

using namespace fhpc;

extern "C" {
// Reads the keyboard and mouse into the game's pad. Called by padUpdate after the controller was read and clamped.
void fhPcKbMousePad(PADStatus* s) {
  ++sFrame;
  const float dt = std::clamp(timeDelta, 0.05f, 4.f);
  SDL_Window* w = aurora_get_window();
  const bool focused = w != nullptr && (SDL_GetWindowFlags(w) & SDL_WINDOW_INPUT_FOCUS) != 0;
  const bool ui = ui_capturing();
  const bool on = cfg("kb_on", 1) != 0;
  sKeys = SDL_GetKeyboardState(&sKeyCount);
  sButtons = SDL_GetMouseState(nullptr, nullptr);
  if (!sEver) { sEver = true; sKbActive = !gPad.connected; }
  if (!ui && pad_in_use()) sKbActive = false;
  if (!gPad.connected) sKbActive = true;
  // Stays on while a menu is open (with no movement), so the camera behind the menu keeps its place.
  sMouseOn = on && sKbActive && cfg("mouse_look", 1) != 0;
  const bool look = sMouseOn && !ui && focused && sWasFocused;
  sDx = look ? sAccX : 0.f;
  sDy = look ? sAccY : 0.f;
  sAccX = sAccY = 0.f;
  float wheelIn = sAccWheel;
  sAccWheel = 0.f;
  if (on && s->err == PAD_ERR_NO_CONTROLLER) s->err = PAD_ERR_NONE;  // the keyboard is the controller
  if (!on || ui || !focused || !sWasFocused) {
    block_held();
    std::memset(sTap, 0, sizeof(sTap));
    sStickX = sStickY = sFlyX = sFlyY = 0.f;
    sWheel = 0.f;
    sCMenuPulse = 0.f;
    sPrevCMenu = false;
    sPageWant = 0;
    sPrevA = false;
    sUseWait = sUsePulse = 0.f;
    sXBit = sRBit = 0;
    sNotch = sWheelKey[0] = sWheelKey[1] = 0.f;
    sPrevItem[0] = sPrevItem[1] = sPrevPage[0] = sPrevPage[1] = true;
    sBindsReady = false;  // keys may be changed in a menu
    sWasFocused = focused;
    return;
  }
  if (!sBindsReady) load_binds();
  // The wheel is two keys like any other. On the item actions it keeps its fine steps; on anything else a notch is a press.
  for (float& t : sWheelKey) t = std::max(0.f, t - dt);
  if (wheelIn != 0.f) {
    const int code = wheelIn > 0.f ? -7 : -8;
    const float n = std::fabs(wheelIn);
    if (sMain[kItemUp] == code) wheelIn = n;
    else if (sMain[kItemDown] == code) wheelIn = -n;
    else {
      sNotch = (sNotch > 0.f) == (wheelIn > 0.f) ? sNotch + wheelIn : wheelIn;
      if (std::fabs(sNotch) >= 0.5f) { sWheelKey[-7 - code] = 3.f; sNotch = 0.f; }
      wheelIn = 0.f;
    }
  }
  release_blocks();
  for (int k = 0; k < 2; ++k) {
    const int i = k == 0 ? kItemUp : kItemDown;
    const bool down = sMain[i] != -7 && sMain[i] != -8 && bind_down(i);
    if (down && !sPrevItem[k]) wheelIn += k == 0 ? 1.f : -1.f;
    sPrevItem[k] = down;
  }

  const int ctx = fhPcInputContext();
  const bool cmenu = fhCMenuIsOpenNow() != 0;
  const bool menu = (ctx & kCtxMenu) != 0;
  // ---- item menu
  const int menuState = fhPcCMenuState();
  const bool pageNext = bind_down(kPageNext), pagePrev = bind_down(kPagePrev);
  if (menuState != 0) {
    if (pageNext && !sPrevPage[0]) sPageWant = std::clamp(sPageWant + 1, -2, 2);
    if (pagePrev && !sPrevPage[1]) sPageWant = std::clamp(sPageWant - 1, -2, 2);
    if (sPrevMenuState == 0 && cfg("cmenu_hint", 0) < 4) {
      cfg_set("cmenu_hint", cfg("cmenu_hint", 0) + 1);
      const bool wheel = sMain[kItemUp] == -7 && sMain[kItemDown] == -8;
      toast((wheel ? std::string("Wheel") : kbm_code_name(sMain[kItemUp]) + " / " + kbm_code_name(sMain[kItemDown])) +
                ": pick   \xC2\xB7   " + kbm_code_name(sMain[kA]) + ": use   \xC2\xB7   " + kbm_code_name(sMain[kPageNext]) +
                ": next page   \xC2\xB7   " + kbm_code_name(sMain[kR]) + ": close", 4.0);
    }
  } else {
    sPageWant = 0;
  }
  sPrevPage[0] = pageNext;
  sPrevPage[1] = pagePrev;
  sPrevMenuState = menuState;
  unsigned b = 0;
  auto add = [&](int i, unsigned bit) { if (bind_down(i)) b |= bit; };
  const bool aDown = bind_down(kA);
  if (menuState == 0) {
    if (sUseWait > 0.f && aDown) block_held();  // the menu went away first: this click was not meant as an attack
    sUseWait = sUsePulse = 0.f;
    if (bind_down(kA)) b |= PAD_BUTTON_A;
  } else {
    // A click while the menu is still opening or turning counts as soon as it stands still.
    const bool still = menuState == 2 && fhPcWheelPending() == 0 && sPageWant == 0 && sCMenuPulse <= 0.f;
    if (aDown && !sPrevA) sUseWait = 60.f;
    if (sUsePulse > 0.f) { sUsePulse -= dt; b |= PAD_BUTTON_A; }
    else if (sUseWait > 0.f) {
      if (still) { sUseWait = 0.f; sUsePulse = 2.f; b |= PAD_BUTTON_A; }
      else sUseWait -= dt;
    }
  }
  sPrevA = aDown;
  add(kB, PAD_BUTTON_B);
  add(kY, PAD_BUTTON_Y);
  add(kZ, PAD_TRIGGER_Z);
  add(kStart, PAD_BUTTON_START);
  add(kL, PAD_TRIGGER_L);
  add(kUp, PAD_BUTTON_UP);
  add(kDown, PAD_BUTTON_DOWN);
  add(kLeft, PAD_BUTTON_LEFT);
  add(kRight, PAD_BUTTON_RIGHT);
  // One key, one job. The only exception: the shield button (right mouse) backs out of menus and aiming, so the
  // hand can stay on the mouse. What a press means is settled when it goes down, so closing a menu does not also raise
  // the shield.
  sXBit = bind_down(kX) ? PAD_BUTTON_X : 0;
  if (!bind_down(kR)) {
    sRBit = 0;
  } else if (sRBit == 0) {
    if (menu || cmenu || (ctx & (kCtxAim | kCtxViewfinder)) != 0) sRBit = PAD_BUTTON_B;
    else sRBit = PAD_TRIGGER_R;
  }
  b |= sXBit | sRBit;
  if (key_down(SDL_SCANCODE_LALT) || key_down(SDL_SCANCODE_RALT)) b &= ~PAD_BUTTON_START;  // Alt+Enter is fullscreen

  // ---- movement: eased over a few hundredths of a second, so turns are curves instead of 45 degree snaps
  float tx = (bind_down(kMainRight) ? 1.f : 0.f) - (bind_down(kMainLeft) ? 1.f : 0.f);
  float ty = (bind_down(kMainUp) ? 1.f : 0.f) - (bind_down(kMainDown) ? 1.f : 0.f);
  float cx = (bind_down(kCRight) ? 1.f : 0.f) - (bind_down(kCLeft) ? 1.f : 0.f);
  float cy = (bind_down(kCUp) ? 1.f : 0.f) - (bind_down(kCDown) ? 1.f : 0.f);
  if (menu) {
    if (tx == 0.f) tx = cx;
    if (ty == 0.f) ty = cy;
  }
  const float len = std::sqrt(tx * tx + ty * ty);
  if (len > 1.f) { tx /= len; ty /= len; }
  if (bind_down(kWalk) && !menu) { tx *= 0.45f; ty *= 0.45f; }
  const float ease = 1.f - std::pow(0.5f, dt);
  sStickX += (tx - sStickX) * ease;
  sStickY += (ty - sStickY) * ease;
  if (std::fabs(tx - sStickX) < 0.03f) sStickX = tx;
  if (std::fabs(ty - sStickY) < 0.03f) sStickY = ty;
  if (menu) { sStickX = tx; sStickY = ty; }  // a quick tap must move a menu
  float ox = sStickX, oy = sStickY;

  // ---- Arwing: the ship follows the hand. Mouse speed is ship speed, and it levels out when the mouse stops.
  if ((ctx & kCtxArwing) != 0) {
    const float g = 4.f * kRadPerCount * sens("mouse_aim_sens");
    const float keep = std::pow(0.88f, dt);
    sFlyX = std::clamp(sFlyX * keep + sDx * g, -1.f, 1.f);
    sFlyY = std::clamp(sFlyY * keep - sDy * g, -1.f, 1.f);
    ox += sFlyX;
    oy += sFlyY;
    // Forward is up for the mouse and the keys (its own switch); the game's stick is the other way round.
    const bool flip = (cfg("mouse_fly_inv", 0) != 0) != (fhConfigInvertArwingY() != 0);
    if (!flip) oy = -oy;
    const float m = std::sqrt(ox * ox + oy * oy);
    if (m > 1.f) { ox /= m; oy /= m; }
  } else {
    sFlyX = sFlyY = 0.f;
  }

  // ---- item menu: its key opens it, then goes on to the next page; the wheel opens it and picks items
  const bool cKey = bind_down(kCMenu);
  const bool cHit = cKey && !sPrevCMenu;
  sPrevCMenu = cKey;
  const bool canOpen = !menu && (ctx & (kCtxAim | kCtxArwing | kCtxViewfinder)) == 0;
  if (cmenu || (ctx & kCtxViewfinder) != 0) {
    sWheel = std::clamp(sWheel + wheelIn, -4.f, 4.f);
    if (menuState != 0 && cHit) sPageWant = std::clamp(sPageWant + 1, -2, 2);
    if (menuState == 2 && sPageWant != 0 && sCMenuPulse <= 0.f) {
      sCMenuPulse = 3.f;
      sPulseDir = sPageWant > 0 ? 1 : 2;
      sPageWant += sPageWant > 0 ? -1 : 1;
    }
  } else {
    sWheel = 0.f;
    if (canOpen && (cHit || std::fabs(wheelIn) >= 0.5f)) {
      if (fhConfigFreeCamera() != 0) FH_NAT(nativeCMenuButton)(nullptr, nullptr);
      else { sCMenuPulse = 3.f; sPulseDir = -1; }
    }
  }
  if (sCMenuPulse > 0.f) {
    sCMenuPulse -= dt;
    if (sPulseDir > 0) cx = sPulseDir == 1 ? 1.f : -1.f; else cy = -1.f;
  }

  auto put = [](s8& dst, float v, float full) {
    if (std::fabs(v) > 0.02f) dst = static_cast<s8>(std::lround(std::clamp(v, -1.f, 1.f) * full));
  };
  put(s->stickX, ox, 72.f);
  put(s->stickY, oy, 72.f);
  put(s->substickX, cx, 59.f);
  put(s->substickY, cy, 59.f);
  s->button = static_cast<u16>(s->button | b);
  if (b & PAD_TRIGGER_L) s->triggerLeft = 150;
  if (b & PAD_TRIGGER_R) s->triggerRight = 150;
  std::memset(sTap, 0, sizeof(sTap));
}

unsigned fhPcPadFrame(void) { return sFrame; }
// 1 while the mouse is in charge of the view: mouse and keyboard were used last.
int fhPcMouseOn(void) { return sMouseOn ? 1 : 0; }
// This frame's mouse movement in radians: +x = turn right, +y = look down.
void fhPcMouseLook(float* x, float* y) {
  const float k = kRadPerCount * sens("mouse_sens");
  *x = sDx * k * (cfg("mouse_inv_x", 0) ? -1.f : 1.f);
  *y = sDy * k * (cfg("mouse_inv_y", 0) ? -1.f : 1.f);
}
void fhPcMouseAim(float* x, float* y) {
  const float k = kRadPerCount * 0.8f * sens("mouse_aim_sens");
  *x = sDx * k * (cfg("mouse_inv_x", 0) ? -1.f : 1.f);
  *y = sDy * k * (cfg("mouse_inv_y", 0) ? -1.f : 1.f);
}
// Wheel notches waiting: +1 = next item (towards the player), -1 = previous, 0 = none.
int fhPcWheelPending(void) { return sWheel <= -0.5f ? 1 : (sWheel >= 0.5f ? -1 : 0); }
int fhPcWheelTake(void) {
  const int n = fhPcWheelPending();
  if (n != 0) sWheel = n > 0 ? std::min(sWheel + 1.f, 0.f) : std::max(sWheel - 1.f, 0.f);
  return n;
}
// Short name of the key behind a button prompt (0 = A, 1 = B, 2 = Y), or NULL while a controller is in use.
const char* fhPcPromptKey(int which) {
  static std::string text[3];
  if (!kbm_active() || !sBindsReady || cfg("key_prompts", 1) == 0) return nullptr;
  const int code = sMain[which == 0 ? kA : (which == 1 ? kB : kY)];
  if (code == 0) return nullptr;
  std::string& t = text[clampi(which, 0, 2)];
  switch (code) {
  case -2: t = "LMB"; break;
  case -3: t = "MMB"; break;
  case -4: t = "RMB"; break;
  case -5: t = "M4"; break;
  case -6: t = "M5"; break;
  case -7: t = "WhUp"; break;
  case -8: t = "WhDn"; break;
  default: t = kbm_code_name(code); break;
  }
  if (t.size() > 5) t.resize(5);
  return t.c_str();
}
} // extern "C"
#endif // !__ANDROID__
