// Thornhollow PC layer: UI kit (rows, toggles, dropdowns, popups), images, toasts, trophies popup, stats overlay.
#ifndef __ANDROID__
#include "fhpc.h"

#include <zlib.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>
#pragma comment(lib, "pdh.lib")
#pragma comment(lib, "psapi.lib")
#endif

// Frame timing of the game (main/frame_timing.h; not included here because its types clash with windows.h).
extern "C" {
extern unsigned char gFhTickStep;
extern unsigned char gFhHighRate;
float fhPowDt(float k);
}

namespace fhpc {

// The palette of the Android "PDA" menu: night blue panels, cyan lines, yellow values.
Theme gTheme = {
    IM_COL32(0x38, 0xBD, 0xF8, 255),  // accent (cyan)
    IM_COL32(0x0E, 0x4A, 0x6E, 238),  // accentDim
    IM_COL32(0x07, 0x15, 0x26, 242),  // panel
    IM_COL32(0x38, 0xBD, 0xF8, 150),  // panelEdge
    IM_COL32(0xE0, 0xF2, 0xFE, 255),  // text
    IM_COL32(0x94, 0xB4, 0xD0, 255),  // textDim
    IM_COL32(0x13, 0x38, 0x5C, 235),  // rowFocus
    IM_COL32(255, 255, 255, 26),      // rowHover
    IM_COL32(0xF5, 0x9E, 0x0B, 255),  // warn
};
bool gPdaStyle = false;
const std::vector<std::string> kOffOn = {"Off", "On"};

namespace {
ImFont* sFont = nullptr;
ImFont* sFontBig = nullptr;
ImFont* sFontMono = nullptr;
ImDrawList* fg() { return ImGui::GetForegroundDrawList(); }
} // namespace

void ui_init_fonts() {
  if (ImGui::GetCurrentContext() == nullptr || sFont != nullptr) return;
  ImGuiIO& io = ImGui::GetIO();
  if (io.Fonts->Fonts.empty()) io.Fonts->AddFontDefault();
  ImFontConfig config;
  config.FontDataOwnedByAtlas = false;
  sFont = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(gFoxhollowSplashFont),
                                         static_cast<int>(gFoxhollowSplashFontSize), 40.f, &config);
  // The trademark sign for the NVIDIA credit comes from Windows; the game's font doesn't have one.
  if (FILE* f = std::fopen("C:\\Windows\\Fonts\\segoeui.ttf", "rb")) {
    std::fclose(f);
    static const ImWchar tmRange[] = {0x2122, 0x2122, 0};
    ImFontConfig merge;
    merge.MergeMode = true;
    io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 40.f, &merge, tmRange);
  }
  // Bold monospace for the in-game menu, like the Android one (falls back to the normal font if Windows has none).
  for (const char* path : {"C:\\Windows\\Fonts\\consolab.ttf", "C:\\Windows\\Fonts\\courbd.ttf"}) {
    if (FILE* f = std::fopen(path, "rb")) {
      std::fclose(f);
      static const ImWchar monoRange[] = {0x20, 0xFF, 0};
      sFontMono = io.Fonts->AddFontFromFileTTF(path, 40.f, nullptr, monoRange);
      if (sFontMono) break;
    }
  }
  static const ImWchar bigRange[] = {0x20, 0x7E, 0};
  ImFontConfig big;
  big.FontDataOwnedByAtlas = false;
  sFontBig = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(gFoxhollowSplashFont),
                                            static_cast<int>(gFoxhollowSplashFontSize), 112.f, &big, bigRange);
}
ImFont* font() { return gPdaStyle && sFontMono ? sFontMono : (sFont ? sFont : ImGui::GetFont()); }
ImFont* font_big() { return sFontBig ? sFontBig : font(); }
ImU32 col(int r, int g, int b, int a) { return IM_COL32(r, g, b, a); }
static ImFont* pick(float size) { return size > 58.f && !gPdaStyle ? font_big() : font(); }
void text_at(ImDrawList* dl, float size, ImVec2 pos, ImU32 color, const std::string& s, bool shadow) {
  ImFont* f = pick(size);
  if (shadow) {
    const float o = std::max(1.f, size * 0.055f);
    dl->AddText(f, size, ImVec2(pos.x + o, pos.y + o), IM_COL32(0, 0, 0, ((color >> 24) & 255) * 190 / 255), s.c_str());
  }
  dl->AddText(f, size, pos, color, s.c_str());
}
float text_w(float size, const std::string& s) { return pick(size)->CalcTextSizeA(size, 100000.f, 0.f, s.c_str()).x; }
static float text_h_wrapped(float size, const std::string& s, float wrap) {
  return pick(size)->CalcTextSizeA(size, 100000.f, wrap, s.c_str()).y;
}
bool mouse_in(ImVec2 a, ImVec2 b) {
  const ImVec2 m = ImGui::GetIO().MousePos;
  return m.x >= a.x && m.x < b.x && m.y >= a.y && m.y < b.y;
}
bool mouse_clicked() { return ImGui::IsMouseClicked(ImGuiMouseButton_Left); }
static bool mouse_moved() {
  const ImVec2 d = ImGui::GetIO().MouseDelta;
  return d.x != 0.f || d.y != 0.f;
}

bool button(ImDrawList* dl, const std::string& label, ImVec2 a, ImVec2 b, float size, bool primary, bool focused) {
  const bool hover = !modal_active() && mouse_in(a, b);
  const float r = (b.y - a.y) * 0.28f;
  if (primary) {
    dl->AddRectFilled(a, b, focused || hover ? gTheme.accentHi : gTheme.accent, r);
  } else {
    dl->AddRectFilled(a, b, focused ? gTheme.rowFocus : (hover ? col(40, 58, 70, 235) : col(18, 28, 34, 225)), r);
    dl->AddRect(a, b, focused ? gTheme.accent : with_alpha(gTheme.line, 90), r, 0, std::max(1.f, size * 0.07f));
  }
  if (focused && primary) dl->AddRect(ImVec2(a.x - 4, a.y - 4), ImVec2(b.x + 4, b.y + 4), col(255, 255, 255, 200), r + 4, 0, 2.5f);
  const float w = text_w(size, label);
  text_at(dl, size, ImVec2((a.x + b.x - w) * 0.5f, (a.y + b.y - size) * 0.5f), primary ? col(4, 18, 30) : gTheme.text, label,
          !primary);
  return hover && mouse_clicked();
}

// ---------------------------------------------------------------- rows
Row row_header(const std::string& t) { Row r; r.kind = Row::Header; r.label = t; return r; }
Row row_note(const std::string& t, bool warn) { Row r; r.kind = Row::Note; r.label = t; r.warn = warn; return r; }
Row row_choice(const std::string& label, std::vector<std::string> opts, int value, std::function<void(int)> set) {
  Row r;
  r.kind = Row::Choice;
  r.label = label;
  r.options = std::move(opts);
  r.value = clampi(value, 0, std::max(0, static_cast<int>(r.options.size()) - 1));
  r.set = std::move(set);
  return r;
}
Row row_action(const std::string& label, const std::string& valueText, std::function<void(int)> run) {
  Row r;
  r.kind = Row::Action;
  r.label = label;
  r.valueText = valueText;
  r.set = std::move(run);
  return r;
}
Row row_cfg(const std::string& label, const std::string& key, int def, std::vector<std::string> opts,
            std::function<void(int)> after) {
  return row_choice(label, std::move(opts), cfg(key, def), [key, after](int v) {
    cfg_set(key, v);
    if (after) after(v);
  });
}

Row row_upscaler(std::function<void()> after) {
  Row r = row_cfg("Upscaling / Anti-Aliasing", "upscaler", 0, {"Off", "NVIDIA DLSS", "AMD FSR"}, [after](int v) {
    if (v != 0 && (upscaler_support() & v) == 0) {
      cfg_set("upscaler", 0);
      toast(v == 1 ? "DLSS needs an NVIDIA RTX card and Direct3D 12." : "FSR needs Direct3D 12.", 4.0);
    }
    if (v == 1 && cfg("upscale_q", 1) == 0) cfg_set("upscale_q", 1);
    after();
  });
  r.hint = "Smooths edges and shimmer using the last few frames. DLSS needs an NVIDIA RTX card; FSR works on any modern card.";
  return r;
}
extern "C" int aurora_fh_hdr_support(void);
void rows_hdr(std::vector<Row>& rows) {
  Row hdr = row_cfg("HDR", "hdr", 0, {"Off", "On"}, [](int v) {
    apply_hdr();
    if (v == 0) return;
    const int can = aurora_fh_hdr_support();
    if ((can & 1) == 0) toast("HDR needs Direct3D 12 or Direct3D 11.", 4.0);
    else if ((can & 2) == 0) toast("Turn on HDR for this screen in Windows display settings, and the game will follow.", 5.0);
  });
  hdr.hint = "For HDR screens, with HDR turned on in Windows. Sunlight, fire and magic get brighter than normal white.";
  rows.push_back(hdr);
  Row white = row_cfg("HDR Brightness", "hdr_white", 0, {"Same as Windows", "100 nits", "150 nits", "200 nits", "250 nits", "300 nits"},
                      [](int) { apply_hdr(); });
  white.hint = "How bright normal white is: menus, text and most of the picture.";
  rows.push_back(white);
  Row high = row_cfg("HDR Highlights", "hdr_highlights", 1, {"Soft", "Normal", "Strong"}, [](int) { apply_hdr(); });
  high.hint = "How much brighter the brightest parts get. Never more than your screen can show.";
  rows.push_back(high);
  Row smooth = row_cfg("Smoother Skies & Fog", "smooth_skies", 1, {"Off", "On"}, [](int) { apply_hdr(); });
  smooth.hint = "Hides the visible colour steps in skies, fog and dark areas.";
  rows.push_back(smooth);
}
Row row_upscale_quality(std::function<void()> after) {
  Row r = row_cfg("Upscaling Quality", "upscale_q", 1, {"Native (FSR only)", "Quality", "Balanced", "Performance"},
                  [after](int v) {
                    if (v == 0 && cfg("upscaler", 0) == 1) {
                      cfg_set("upscale_q", 1);
                      toast("Native is only for AMD FSR. DLSS uses Quality.", 4.0);
                    }
                    after();
                  });
  r.hint = "Native looks best (FSR only). The others draw the game smaller and rebuild it at full size, which is faster.";
  return r;
}

// ---------------------------------------------------------------- navigation
namespace {
struct Repeat {
  double next = 0;
  bool held = false;
  bool fire(bool down, double now) {
    if (!down) { held = false; return false; }
    if (!held) { held = true; next = now + 0.34; return true; }
    if (now >= next) { next = now + 0.085; return true; }
    return false;
  }
};
} // namespace
Nav read_nav() {
  static Repeat ru, rd, rl, rr;
  const double t = now_sec();
  Nav n = gTestNav;
  gTestNav = Nav{};
  n.up |= ru.fire(pad_down(SDL_GAMEPAD_BUTTON_DPAD_UP) || key_down(SDL_SCANCODE_UP) || gPad.ly < -0.6f, t);
  n.down |= rd.fire(pad_down(SDL_GAMEPAD_BUTTON_DPAD_DOWN) || key_down(SDL_SCANCODE_DOWN) || gPad.ly > 0.6f, t);
  n.left |= rl.fire(pad_down(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || key_down(SDL_SCANCODE_LEFT) || gPad.lx < -0.6f, t);
  n.right |= rr.fire(pad_down(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || key_down(SDL_SCANCODE_RIGHT) || gPad.lx > 0.6f, t);
  n.accept |= pad_hit(SDL_GAMEPAD_BUTTON_SOUTH) || key_hit(SDL_SCANCODE_RETURN) || key_hit(SDL_SCANCODE_SPACE) ||
              key_hit(SDL_SCANCODE_KP_ENTER);
  n.back |= pad_hit(SDL_GAMEPAD_BUTTON_EAST) || key_hit(SDL_SCANCODE_ESCAPE) || key_hit(SDL_SCANCODE_BACKSPACE);
  n.tabPrev |= pad_hit(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) || key_hit(SDL_SCANCODE_Q) || key_hit(SDL_SCANCODE_PAGEUP);
  n.tabNext |= pad_hit(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) || key_hit(SDL_SCANCODE_E) || key_hit(SDL_SCANCODE_PAGEDOWN);
  n.x |= pad_hit(SDL_GAMEPAD_BUTTON_WEST);
  n.y |= pad_hit(SDL_GAMEPAD_BUTTON_NORTH);
  n.acceptHeld = pad_down(SDL_GAMEPAD_BUTTON_SOUTH) || key_down(SDL_SCANCODE_RETURN) || key_down(SDL_SCANCODE_SPACE);
  return n;
}

// ---------------------------------------------------------------- list
static bool selectable(const Row& r) { return r.kind == Row::Choice || r.kind == Row::Action; }
void List::fix_focus() {
  const int n = static_cast<int>(rows.size());
  if (n == 0) { focus = 0; return; }
  focus = clampi(focus, 0, n - 1);
  if (selectable(rows[focus])) return;
  for (int i = focus; i < n; ++i) if (selectable(rows[i])) { focus = i; return; }
  for (int i = focus; i >= 0; --i) if (selectable(rows[i])) { focus = i; return; }
}
void List::move(int dx, int dy) {
  const int n = static_cast<int>(rows.size());
  if (focus < 0 || focus >= n) return;
  const Row& c = rows[focus];
  const float cx = (c.x0 + c.x1) * 0.5f;
  int best = -1;
  float bestScore = 1e30f;
  for (int i = 0; i < n; ++i) {
    const Row& r = rows[i];
    if (i == focus || !selectable(r)) continue;
    float score;
    if (dy != 0) {
      const float d = dy > 0 ? r.y0 - c.y1 : c.y0 - r.y1;
      if (d < -1.f) continue;
      const bool overlap = r.x0 < c.x1 - 1.f && r.x1 > c.x0 + 1.f;
      score = d * 1000.f + (overlap ? 0.f : 400.f) + std::fabs((r.x0 + r.x1) * 0.5f - cx);
    } else {
      const float d = dx > 0 ? r.x0 - c.x1 : c.x0 - r.x1;
      if (d < -1.f) continue;
      if (!(r.y0 < c.y1 - 1.f && r.y1 > c.y0 + 1.f)) continue;
      score = d;
    }
    if (score < bestScore) { bestScore = score; best = i; }
  }
  if (best >= 0) focus = best;
  else if (dx < 0) edgeLeft = true;
}
void List::activate(int index) {
  if (index < 0 || index >= static_cast<int>(rows.size())) return;
  Row& r = rows[index];
  if (!selectable(r)) return;
  if (r.locked) { toast(r.lockMsg.empty() ? "This is locked right now" : r.lockMsg); return; }
  if (r.kind == Row::Action) {
    changed = true;
    if (r.set) r.set(0);
    return;
  }
  if (r.options.empty()) return;
  if (r.options.size() <= 2) {
    r.value = (r.value + 1) % static_cast<int>(r.options.size());
    changed = true;
    if (r.set) r.set(r.value);
  } else {
    dropRow = index;
    dropSel = r.value;
    dropScroll = 0;
  }
}

static void draw_toggle(ImDrawList* dl, ImVec2 a, float w, float h, bool on, bool focus) {
  const ImVec2 b(a.x + w, a.y + h);
  dl->AddRectFilled(a, b, on ? gTheme.accent : col(52, 60, 66, 255), h * 0.5f);
  if (focus) dl->AddRect(ImVec2(a.x - 2, a.y - 2), ImVec2(b.x + 2, b.y + 2), col(255, 255, 255, 190), h * 0.5f + 2, 0, 1.5f);
  const float kr = h * 0.5f - h * 0.14f;
  const float kx = on ? b.x - h * 0.5f : a.x + h * 0.5f;
  dl->AddCircleFilled(ImVec2(kx, a.y + h * 0.5f), kr, on ? col(4, 20, 34) : col(190, 198, 205), 24);
}
static void draw_chevron(ImDrawList* dl, ImVec2 c, float s, ImU32 color) {
  dl->AddTriangleFilled(ImVec2(c.x - s, c.y - s * 0.5f), ImVec2(c.x + s, c.y - s * 0.5f), ImVec2(c.x, c.y + s * 0.7f), color);
}

bool List::run(const Nav& navIn, float x, float y, float w, float h, float u) {
  ImGuiIO& io = ImGui::GetIO();
  ImDrawList* dl = fg();
  edgeLeft = false;
  changed = false;
  std::function<void()> pending;  // row callbacks run after drawing, so a rebuild never blanks a frame
  int activateAt = -1;
  const bool blocked = modal_active();
  Nav nav = blocked ? Nav{} : navIn;
  const float s = rowScale;
  const float gap = 9.f * u * s;
  const float colW = twoColumns ? (w - gap) * 0.5f : w;
  const float labelSize = 24.f * u * s, hintSize = 18.f * u * s;

  // ---- layout (content coordinates)
  float cy = 0, pendingH = 0;
  Row* leftRow = nullptr;
  int column = 0;
  for (Row& r : rows) {
    const bool wide = !twoColumns || r.full || !selectable(r);
    float rh = 56.f * u * s;
    if (r.kind == Row::Header) rh = 46.f * u * s;
    else if (r.kind == Row::Space) rh = 12.f * u * s;
    else if (r.kind == Row::Note) rh = text_h_wrapped(19.f * u * s, r.label, w - 20.f * u) + 10.f * u * s;
    else if (!r.hint.empty()) rh = 60.f * u * s + text_h_wrapped(hintSize, r.hint, (wide ? w : colW) * 0.62f);
    if (wide) {
      if (column == 1) { cy += pendingH + gap; column = 0; }
      r.x0 = 0; r.x1 = w; r.y0 = cy; r.y1 = cy + rh;
      cy += rh + (r.kind == Row::Header || r.kind == Row::Note ? 3.f * u : gap);
    } else if (column == 0) {
      r.x0 = 0; r.x1 = colW; r.y0 = cy; r.y1 = cy + rh;
      pendingH = rh;
      column = 1;
      leftRow = &r;
    } else {
      const float both = std::max(pendingH, rh);  // the two rows of a pair share one height
      r.x0 = colW + gap; r.x1 = w; r.y0 = cy; r.y1 = cy + both;
      if (leftRow) leftRow->y1 = cy + both;
      cy += both + gap;
      column = 0;
    }
  }
  if (column == 1) cy += pendingH + gap;
  contentH = cy;
  fix_focus();

  // ---- keyboard / pad
  const int n = static_cast<int>(rows.size());
  if (dropRow >= n) dropRow = -1;
  if (dropRow >= 0) {
    Row& r = rows[dropRow];
    const int count = static_cast<int>(r.options.size());
    if (nav.up) dropSel = (dropSel + count - 1) % count;
    if (nav.down) dropSel = (dropSel + 1) % count;
    if (nav.accept) {
      r.value = dropSel;
      changed = true;
      dropRow = -1;
      if (r.set) pending = [fn = r.set, v = r.value] { fn(v); };
    } else if (nav.back || nav.left) {
      dropRow = -1;
    }
  } else if (n > 0) {
    if (nav.up) move(0, -1);
    if (nav.down) move(0, 1);
    if (twoColumns) {
      if (nav.left) move(-1, 0);
      if (nav.right) move(1, 0);
    } else if ((nav.left || nav.right) && focus < n && rows[focus].kind == Row::Choice && !rows[focus].locked &&
               !rows[focus].options.empty()) {
      Row& r = rows[focus];
      const int count = static_cast<int>(r.options.size());
      r.value = ((r.value + (nav.right ? 1 : -1)) % count + count) % count;
      changed = true;
      if (r.set) pending = [fn = r.set, v = r.value] { fn(v); };
    } else if (nav.left) {
      edgeLeft = true;
    }
    if (nav.accept) activateAt = focus;
  }

  // ---- scrolling
  const float maxScroll = std::max(0.f, contentH - h);
  if (focus != seenFocus && focus < n && n > 0) {
    seenFocus = focus;
    const Row& r = rows[focus];
    const float margin = 70.f * u;
    if (r.y1 - scroll > h - margin) scroll = r.y1 - h + margin;
    if (r.y0 - scroll < margin) scroll = r.y0 - margin;
  }
  const bool mouseHere = !blocked && mouse_in(ImVec2(x, y), ImVec2(x + w, y + h));
  if (mouseHere && dropRow < 0 && io.MouseWheel != 0.f) scroll -= io.MouseWheel * 110.f * u;
  scroll = std::clamp(scroll, 0.f, maxScroll);

  // ---- draw rows
  dl->PushClipRect(ImVec2(x - 6.f * u, y), ImVec2(x + w + 6.f * u, y + h), true);
  int clicked = -1;
  for (int i = 0; i < n; ++i) {
    Row& r = rows[i];
    const ImVec2 a(x + r.x0, y + r.y0 - scroll), b(x + r.x1, y + r.y1 - scroll);
    if (b.y < y || a.y > y + h) continue;
    if (r.kind == Row::Space) continue;
    if (r.kind == Row::Header && gPdaStyle) {
      const float hs = 21.f * u * s, my = b.y - 19.f * u * s;
      dl->AddTriangleFilled(ImVec2(a.x + 4.f * u, my - 6.f * u), ImVec2(a.x + 4.f * u, my + 6.f * u), ImVec2(a.x + 13.f * u, my), gTheme.accent);
      text_at(dl, hs, ImVec2(a.x + 24.f * u, my - hs * 0.5f), gTheme.accent, r.label, false);
      continue;
    }
    if (r.kind == Row::Header) {
      text_at(dl, 19.f * u * s, ImVec2(a.x + 2.f * u, b.y - 30.f * u * s), gTheme.accent, r.label);
      const float tw = text_w(19.f * u * s, r.label);
      dl->AddLine(ImVec2(a.x + tw + 14.f * u, b.y - 19.f * u * s), ImVec2(b.x, b.y - 19.f * u * s), with_alpha(gTheme.line, 70), 1.f);
      continue;
    }
    if (r.kind == Row::Note) {
      dl->AddText(font(), 19.f * u * s, ImVec2(a.x + 4.f * u, a.y + 4.f * u * s), r.warn ? gTheme.warn : gTheme.textDim,
                  r.label.c_str(), nullptr, w - 20.f * u);
      continue;
    }
    const bool isFocus = i == focus;
    const bool hover = mouseHere && dropRow < 0 && mouse_in(a, b);
    if (hover && mouse_moved()) { focus = i; seenFocus = i; }
    const float rad = gPdaStyle ? 8.f * u : 10.f * u;
    const ImU32 kYellow = gTheme.value;
    if (gPdaStyle) {
      dl->AddRectFilled(a, b, isFocus ? col(0x13, 0x38, 0x5C, 0xCC) : col(0x0B, 0x1F, 0x36, 0x55), rad);
      dl->AddRect(a, b, isFocus ? kYellow : col(0x38, 0xBD, 0xF8, 0x55), rad, 0, (isFocus ? 3.6f : 2.f) * u);
    } else {
      dl->AddRectFilled(a, b, isFocus ? gTheme.rowFocus : (hover ? gTheme.hover : col(255, 255, 255, 13)), rad);
      if (isFocus) dl->AddRect(a, b, kYellow, rad, 0, 2.f * u);
    }
    const float padX = 18.f * u;
    const bool hasHint = !r.hint.empty();
    const float ly = hasHint ? a.y + 12.f * u * s : (a.y + b.y - labelSize) * 0.5f;
    // value side
    float valueLeft = b.x - padX;
    const float midY = hasHint ? a.y + 12.f * u * s + labelSize * 0.5f : (a.y + b.y) * 0.5f;
    if (r.locked) {
      const std::string v = r.valueText.empty() ? "Locked" : r.valueText;
      valueLeft -= text_w(labelSize * 0.92f, v);
      text_at(dl, labelSize * 0.92f, ImVec2(valueLeft, midY - labelSize * 0.46f), gPdaStyle ? col(0x47, 0x55, 0x69) : col(140, 146, 150), v);
    } else if (r.kind == Row::Choice && !r.options.empty()) {
      const bool offOn = r.options.size() == 2 && r.options[0] == "Off" && r.options[1] == "On";
      if (offOn && gPdaStyle) {
        const std::string& v = r.options[r.value == 1 ? 1 : 0];
        valueLeft -= text_w(labelSize, v);
        text_at(dl, labelSize, ImVec2(valueLeft, midY - labelSize * 0.5f), kYellow, v, false);
      } else if (offOn) {
        const float tw = 58.f * u * s, th = 30.f * u * s;
        valueLeft -= tw;
        draw_toggle(dl, ImVec2(valueLeft, midY - th * 0.5f), tw, th, r.value == 1, false);
      } else {
        const std::string& v = r.options[clampi(r.value, 0, static_cast<int>(r.options.size()) - 1)];
        if (r.options.size() > 2) {
          if (gPdaStyle)
            dl->AddTriangleFilled(ImVec2(valueLeft - 14.f * u, midY - 4.f * u), ImVec2(valueLeft, midY - 4.f * u), ImVec2(valueLeft - 7.f * u, midY + 5.f * u), kYellow);
          else draw_chevron(dl, ImVec2(valueLeft - 7.f * u, midY), 6.f * u * s, isFocus ? col(255, 255, 255) : gTheme.accent);
          valueLeft -= 24.f * u;
        }
        const float vs = gPdaStyle ? labelSize : labelSize * 0.92f;
        valueLeft -= text_w(vs, v);
        text_at(dl, vs, ImVec2(valueLeft, midY - vs * 0.5f), kYellow, v, !gPdaStyle);
      }
    } else if (r.kind == Row::Action) {
      if (r.accent && gPdaStyle) {
        valueLeft -= text_w(labelSize, r.valueText);
        text_at(dl, labelSize, ImVec2(valueLeft, midY - labelSize * 0.5f), kYellow, r.valueText, false);
      } else if (r.accent) {
        const float bw = text_w(labelSize * 0.85f, r.valueText) + 34.f * u, bh = 36.f * u * s;
        valueLeft -= bw;
        const ImVec2 ba(valueLeft, midY - bh * 0.5f), bb(valueLeft + bw, midY + bh * 0.5f);
        dl->AddRectFilled(ba, bb, isFocus ? gTheme.accentHi : gTheme.accent, bh * 0.3f);
        text_at(dl, labelSize * 0.85f, ImVec2(ba.x + 17.f * u, midY - labelSize * 0.43f), col(4, 18, 30), r.valueText, false);
      } else if (!r.valueText.empty()) {
        valueLeft -= text_w(labelSize * 0.88f, r.valueText);
        text_at(dl, labelSize * 0.88f, ImVec2(valueLeft, midY - labelSize * 0.44f),
                r.warn ? gTheme.warn : kYellow, r.valueText, !gPdaStyle);
      }
    }
    dl->PushClipRect(ImVec2(a.x, a.y), ImVec2(std::max(a.x + 10.f, valueLeft - 10.f * u), b.y), true);
    text_at(dl, labelSize, ImVec2(a.x + padX, ly), r.locked ? (gPdaStyle ? col(0x64, 0x74, 0x8B) : col(170, 176, 180)) : gTheme.text, r.label, !gPdaStyle);
    dl->PopClipRect();
    if (hasHint)
      dl->AddText(font(), hintSize, ImVec2(a.x + padX, ly + labelSize + 7.f * u * s), gTheme.textDim, r.hint.c_str(), nullptr,
                  (b.x - a.x) * 0.62f);
    if (hover && mouse_clicked()) clicked = i;
  }
  dl->PopClipRect();
  if (maxScroll > 0.f) {
    const float barH = std::max(40.f * u, h * h / contentH);
    const float barY = y + (h - barH) * (scroll / maxScroll);
    dl->AddRectFilled(ImVec2(x + w + 10.f * u, y), ImVec2(x + w + 15.f * u, y + h), col(255, 255, 255, 14), 3.f);
    dl->AddRectFilled(ImVec2(x + w + 10.f * u, barY), ImVec2(x + w + 15.f * u, barY + barH), with_alpha(gTheme.line, 190), 3.f);
  }

  // ---- dropdown
  if (dropRow >= 0 && dropRow < n) {
    Row& r = rows[dropRow];
    const int count = static_cast<int>(r.options.size());
    const float itemH = 42.f * u * s, ts = 22.f * u * s;
    float dw = 250.f * u;
    for (const auto& o : r.options) dw = std::max(dw, text_w(ts, o) + 70.f * u);
    const int visible = std::min(count, 10);
    const float dh = visible * itemH + 12.f * u;
    float dx = x + r.x1 - dw;
    float dy = y + r.y1 - scroll + 4.f * u;
    if (dy + dh > io.DisplaySize.y - 12.f * u) dy = std::max(12.f * u, y + r.y0 - scroll - dh - 4.f * u);
    dx = std::clamp(dx, 8.f * u, io.DisplaySize.x - dw - 8.f * u);
    if (dropSel < static_cast<int>(dropScroll)) dropScroll = static_cast<float>(dropSel);
    if (dropSel >= static_cast<int>(dropScroll) + visible) dropScroll = static_cast<float>(dropSel - visible + 1);
    const ImVec2 a(dx, dy), b(dx + dw, dy + dh);
    const bool inside = mouse_in(a, b);
    if (inside && io.MouseWheel != 0.f)
      dropScroll = std::clamp(dropScroll - io.MouseWheel, 0.f, static_cast<float>(count - visible));
    dl->AddRectFilled(ImVec2(a.x + 6.f * u, a.y + 8.f * u), ImVec2(b.x + 6.f * u, b.y + 8.f * u), col(0, 0, 0, 120), 12.f * u);
    dl->AddRectFilled(a, b, col(0x07, 0x15, 0x26, 0xF8), (gPdaStyle ? 10.f : 12.f) * u);
    dl->AddRect(a, b, gTheme.accent, (gPdaStyle ? 10.f : 12.f) * u, 0, (gPdaStyle ? 3.2f : 2.f) * u);
    const int first = static_cast<int>(dropScroll);
    bool closeDrop = false;
    for (int k = 0; k < visible; ++k) {
      const int idx = first + k;
      if (idx >= count) break;
      const ImVec2 ia(a.x + 6.f * u, a.y + 6.f * u + k * itemH), ib(b.x - 6.f * u, a.y + 6.f * u + (k + 1) * itemH);
      const bool hov = !blocked && mouse_in(ia, ib);
      if (hov && mouse_moved()) dropSel = idx;
      if (idx == dropSel) {
        dl->AddRectFilled(ia, ib, gTheme.rowFocus, 8.f * u);
        dl->AddRect(ia, ib, gTheme.value, 8.f * u, 0, (gPdaStyle ? 3.f : 1.5f) * u);
      }
      if (idx == r.value) dl->AddCircleFilled(ImVec2(ia.x + 16.f * u, (ia.y + ib.y) * 0.5f), 5.f * u, gTheme.value, 16);
      text_at(dl, ts, ImVec2(ia.x + 34.f * u, (ia.y + ib.y - ts) * 0.5f), idx == r.value ? gTheme.value : gTheme.text,
              r.options[idx], !gPdaStyle);
      if (hov && mouse_clicked()) {
        r.value = idx;
        changed = true;
        if (r.set) pending = [fn = r.set, idx] { fn(idx); };
        closeDrop = true;
      }
    }
    if (count > visible) {
      const float t = dropScroll / static_cast<float>(count - visible);
      const float barH = dh * visible / count;
      dl->AddRectFilled(ImVec2(b.x - 5.f * u, a.y + (dh - barH) * t), ImVec2(b.x - 2.f * u, a.y + (dh - barH) * t + barH),
                        with_alpha(gTheme.line, 200), 2.f);
    }
    if (closeDrop || (!blocked && mouse_clicked() && !inside)) dropRow = -1;
    if (pending) pending();
    return dropRow >= 0;
  }
  if (clicked >= 0) {
    focus = clicked;
    seenFocus = clicked;
    activateAt = clicked;
  }
  if (pending) pending();
  else if (activateAt >= 0) activate(activateAt);
  return dropRow >= 0;
}

// ---------------------------------------------------------------- popups
namespace {
struct Modal {
  int kind = 0;  // 0 none, 1 capture menu, 2 capture listening, 3 confirm
  int openedFrame = 0;
  int listenTicks = 0;  // 60 Hz ticks spent listening (kind 2)
  std::string title, body, yes, defLabel, clearLabel;
  bool keyboard = false, hold = false;
  bool direct = false;  // kind 2 opened straight away: Delete clears
  int focus = 0;
  float holdT = 0;
  double listenUntil = 0;
  std::function<void(int, int)> captureDone;
  std::function<void()> confirmDone;
};
Modal sModal;
} // namespace
bool modal_active() { return sModal.kind != 0; }
void capture_open(const std::string& title, bool keyboard, const std::string& defaultLabel, const std::string& clearLabel,
                  std::function<void(int, int)> done) {
  sModal = Modal{};
  sModal.kind = 1;
  sModal.openedFrame = ImGui::GetFrameCount();
  sModal.title = title;
  sModal.keyboard = keyboard;
  sModal.defLabel = defaultLabel;
  sModal.clearLabel = clearLabel;
  sModal.captureDone = std::move(done);
}
void capture_key(const std::string& title, const std::string& hint, std::function<void(int, int)> done) {
  sModal = Modal{};
  sModal.kind = 2;
  sModal.openedFrame = ImGui::GetFrameCount();
  sModal.title = title;
  sModal.body = hint;
  sModal.keyboard = sModal.direct = true;
  sModal.listenUntil = now_sec() + 8.0;
  sModal.captureDone = std::move(done);
}
void confirm_open(const std::string& title, const std::string& body, const std::string& yes, bool hold,
                  std::function<void()> onYes) {
  sModal = Modal{};
  sModal.kind = 3;
  sModal.openedFrame = ImGui::GetFrameCount();
  sModal.title = title;
  sModal.body = body;
  sModal.yes = yes;
  sModal.hold = hold;
  sModal.focus = 1;  // Cancel
  sModal.confirmDone = std::move(onYes);
}
bool modal_run(const Nav& navIn, float u) {
  if (sModal.kind == 0) return false;
  ImGuiIO& io = ImGui::GetIO();
  ImDrawList* dl = fg();
  const float W = io.DisplaySize.x, H = io.DisplaySize.y;
  const bool fresh = ImGui::GetFrameCount() <= sModal.openedFrame + 1;
  const Nav nav = fresh ? Nav{} : navIn;
  const bool click = !fresh && mouse_clicked();
  dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), col(0, 0, 0, 165));
  const float pw = 760.f * u;
  auto panel = [&](float ph) {
    const ImVec2 a((W - pw) * 0.5f, (H - ph) * 0.5f), b((W + pw) * 0.5f, (H + ph) * 0.5f);
    dl->AddRectFilled(a, b, col(10, 20, 24, 252), 18.f * u);
    dl->AddRect(a, b, gTheme.accent, 18.f * u, 0, 2.f * u);
    return a;
  };
  auto finish_capture = [&](int result, int code) {
    auto done = std::move(sModal.captureDone);
    sModal = Modal{};
    if (done) done(result, code);
  };
  if (sModal.kind == 1) {
    std::vector<std::string> opts;
    std::vector<int> ids;
    opts.push_back(sModal.keyboard ? "Press a New Key" : "Press a New Button");
    ids.push_back(1);
    if (!sModal.defLabel.empty()) { opts.push_back(sModal.defLabel); ids.push_back(2); }
    if (!sModal.clearLabel.empty()) { opts.push_back(sModal.clearLabel); ids.push_back(3); }
    opts.push_back("Cancel");
    ids.push_back(0);
    const int count = static_cast<int>(opts.size());
    const float itemH = 58.f * u;
    const float ph = 110.f * u + count * (itemH + 8.f * u) + 22.f * u;
    const ImVec2 a = panel(ph);
    text_at(dl, 30.f * u, ImVec2(a.x + 34.f * u, a.y + 30.f * u), gTheme.accent, sModal.title);
    if (nav.up) sModal.focus = (sModal.focus + count - 1) % count;
    if (nav.down) sModal.focus = (sModal.focus + 1) % count;
    int chosen = -1;
    for (int i = 0; i < count; ++i) {
      const ImVec2 ia(a.x + 30.f * u, a.y + 96.f * u + i * (itemH + 8.f * u)), ib(a.x + pw - 30.f * u, ia.y + itemH);
      const bool hov = mouse_in(ia, ib);
      if (hov && mouse_moved()) sModal.focus = i;
      const bool f = i == sModal.focus;
      dl->AddRectFilled(ia, ib, f ? gTheme.rowFocus : col(255, 255, 255, 14), 10.f * u);
      if (f) dl->AddRect(ia, ib, gTheme.accent, 10.f * u, 0, 2.f * u);
      text_at(dl, 25.f * u, ImVec2(ia.x + 20.f * u, (ia.y + ib.y - 25.f * u) * 0.5f), gTheme.text, opts[i]);
      if (hov && click) chosen = i;
    }
    if (nav.accept) chosen = sModal.focus;
    if (nav.back) { finish_capture(0, 0); return true; }
    if (chosen >= 0) {
      const int id = ids[chosen];
      if (id == 1) {
        sModal.kind = 2;
        sModal.openedFrame = ImGui::GetFrameCount();
        sModal.listenUntil = now_sec() + 6.0;
      } else {
        finish_capture(id, 0);
      }
    }
    return true;
  }
  if (sModal.kind == 2) {
    const float wrapW = pw - 68.f * u, extra = sModal.body.empty() ? 0.f : text_h_wrapped(20.f * u, sModal.body, wrapW) + 16.f * u;
    ImVec2 a = panel(250.f * u + extra);
    if (extra > 0.f) dl->AddText(font(), 20.f * u, ImVec2(a.x + 34.f * u, a.y + 78.f * u), gTheme.textDim, sModal.body.c_str(), nullptr, wrapW);
    text_at(dl, 30.f * u, ImVec2(a.x + 34.f * u, a.y + 30.f * u), gTheme.accent, sModal.title);
    a.y += extra;
    const double left = sModal.listenUntil - now_sec();
    const std::string msg = sModal.keyboard ? "Press a key, a mouse button or turn the wheel..." : "Press the controller button you want to use...";
    text_at(dl, 26.f * u, ImVec2(a.x + 34.f * u, a.y + 100.f * u), gTheme.text, msg);
    char b[64];
    std::snprintf(b, sizeof(b), sModal.direct ? "Cancels in %d   -   Delete leaves it with no key" : "Cancels in %d   -   Esc cancels", static_cast<int>(std::ceil(std::max(0.0, left))));
    text_at(dl, 20.f * u, ImVec2(a.x + 34.f * u, a.y + 150.f * u), gTheme.textDim, b);
    const float frac = static_cast<float>(std::clamp(left / (sModal.direct ? 8.0 : 6.0), 0.0, 1.0));
    dl->AddRectFilled(ImVec2(a.x + 34.f * u, a.y + 196.f * u), ImVec2(a.x + pw - 34.f * u, a.y + 204.f * u), col(255, 255, 255, 30), 4.f);
    dl->AddRectFilled(ImVec2(a.x + 34.f * u, a.y + 196.f * u),
                      ImVec2(a.x + 34.f * u + (pw - 68.f * u) * frac, a.y + 204.f * u), gTheme.accent, 4.f);
    if (left <= 0 || (!sModal.direct && key_hit(SDL_SCANCODE_ESCAPE))) {  // for a key of the keyboard, Esc is a key like any other
      finish_capture(0, 0); return true; }
    sModal.listenTicks += gFhTickStep;
    if (ImGui::GetFrameCount() > sModal.openedFrame + 8 && (!gFhHighRate || sModal.listenTicks > 8)) {
      if (sModal.direct && key_hit(SDL_SCANCODE_DELETE)) { finish_capture(3, 0); return true; }
      const int code = sModal.keyboard ? (any_key_hit() != 0 ? any_key_hit() : any_mouse_hit()) : any_pad_hit();
      if (sModal.keyboard ? code != 0 : code >= 0) finish_capture(1, code);
    }
    return true;
  }
  // confirm
  const float wrap = pw - 68.f * u;
  const float bodyH = text_h_wrapped(23.f * u, sModal.body, wrap);
  const float ph = 100.f * u + bodyH + 130.f * u;
  const ImVec2 a = panel(ph);
  text_at(dl, 30.f * u, ImVec2(a.x + 34.f * u, a.y + 30.f * u), gTheme.warn, sModal.title);
  dl->AddText(font(), 23.f * u, ImVec2(a.x + 34.f * u, a.y + 86.f * u), gTheme.text, sModal.body.c_str(), nullptr, wrap);
  if (nav.left || nav.right) sModal.focus = 1 - sModal.focus;
  const float by = a.y + ph - 92.f * u, bw = (pw - 68.f * u - 16.f * u) * 0.5f, bh = 60.f * u;
  const ImVec2 ya(a.x + 34.f * u, by), yb(ya.x + bw, by + bh), ca(yb.x + 16.f * u, by), cb(ca.x + bw, by + bh);
  if (mouse_in(ya, yb) && mouse_moved()) sModal.focus = 0;
  if (mouse_in(ca, cb) && mouse_moved()) sModal.focus = 1;
  const std::string yesLabel = sModal.hold ? ("Hold: " + sModal.yes) : sModal.yes;
  const bool yesClick = button(dl, yesLabel, ya, yb, 23.f * u, false, sModal.focus == 0);
  const bool cancelClick = button(dl, "Cancel", ca, cb, 23.f * u, false, sModal.focus == 1);
  bool yes = false;
  if (sModal.hold) {
    const bool holding = !fresh && ((sModal.focus == 0 && navIn.acceptHeld) ||
                                    (mouse_in(ya, yb) && ImGui::IsMouseDown(ImGuiMouseButton_Left)));
    sModal.holdT = holding ? sModal.holdT + io.DeltaTime / 1.3f : 0.f;
    if (sModal.holdT > 0.f)
      dl->AddRectFilled(ImVec2(ya.x, yb.y - 8.f * u), ImVec2(ya.x + bw * std::min(1.f, sModal.holdT), yb.y), gTheme.warn, 4.f);
    yes = sModal.holdT >= 1.f;
  } else {
    yes = (click && yesClick) || (nav.accept && sModal.focus == 0);
  }
  if (yes) {
    auto done = std::move(sModal.confirmDone);
    sModal = Modal{};
    if (done) done();
    return true;
  }
  if ((click && cancelClick) || nav.back || (nav.accept && sModal.focus == 1)) sModal = Modal{};
  return true;
}

// ---------------------------------------------------------------- toast
namespace {
std::string sToast;
double sToastUntil = 0, sToastFrom = 0;
} // namespace
void toast(const std::string& text, double seconds) {
  sToast = text;
  sToastFrom = now_sec();
  sToastUntil = sToastFrom + seconds;
}
void draw_toast(float u) {
  const double t = now_sec();
  if (t >= sToastUntil || sToast.empty()) return;
  ImGuiIO& io = ImGui::GetIO();
  const float W = io.DisplaySize.x, H = io.DisplaySize.y;
  const float fade = static_cast<float>(std::min({1.0, (t - sToastFrom) / 0.15, (sToastUntil - t) / 0.3}));
  const int alpha = static_cast<int>(255 * std::clamp(fade, 0.f, 1.f));
  const float size = 24.f * u;
  const float wrap = std::min(W * 0.8f, 1400.f * u);
  const ImVec2 ts = font()->CalcTextSizeA(size, 100000.f, wrap, sToast.c_str());
  const float y = H * 0.885f - ts.y * 0.5f;
  const ImVec2 a((W - ts.x) * 0.5f - 22.f * u, y - 12.f * u), b((W + ts.x) * 0.5f + 22.f * u, y + ts.y + 12.f * u);
  ImDrawList* dl = fg();
  dl->AddRectFilled(a, b, col(9, 22, 18, alpha * 240 / 255), 12.f * u);
  dl->AddRect(a, b, col(64, 232, 152, alpha), 12.f * u, 0, 1.5f * u);
  dl->AddText(font(), size, ImVec2((W - ts.x) * 0.5f, y), col(236, 250, 243, alpha), sToast.c_str(), nullptr, wrap);
}

// ---------------------------------------------------------------- trophies
extern "C" unsigned long long fhAchMask(void);  // foxhollow_config.c
extern "C" void fhPcTrophySound(void);          // player.c
namespace {
struct Trophy { int id; const char* name; const char* how; int counter; int target; };  // id = its bit in the save file
constexpr Trophy kTrophies[] = {
    {-1, "STORY", "", -1, 0},
    {0, "Get the Staff", "Find Krystal's staff.", -1, 0},
    {34, "Good Boy", "Rescue Tricky on Ice Mountain.", -1, 0},
    {37, "Royal Rescue", "Save the Queen of the EarthWalkers.", -1, 0},
    {14, "Spellstone: DarkIce Mines", "Put the spellstone from DarkIce Mines back in its temple.", -1, 0},
    {38, "Queen of the Skies", "Free the CloudRunner Queen.", -1, 0},
    {39, "Back to the Nest", "Rescue the baby CloudRunners.", -1, 0},
    {15, "Spellstone: CloudRunner", "Put the spellstone from CloudRunner Fortress back in its temple.", -1, 0},
    {40, "One of the Tribe", "Pass the tests in LightFoot Village.", -1, 0},
    {41, "Egg Sitter", "Save the ThornTail eggs in ThornTail Hollow.", -1, 0},
    {16, "Spellstone: Walled City", "Put the spellstone from the Walled City back in its temple.", -1, 0},
    {43, "Jailbreak", "Free the EarthWalker, the HighTop and the CloudRunner at Dragon Rock.", -1, 0},
    {17, "Spellstone: Dragon Rock", "Put the spellstone from Dragon Rock back in its temple.", -1, 0},
    {8, "Krazoa Spirit 1 Returned", "Bring the first Krazoa Spirit to Krazoa Palace.", -1, 0},
    {9, "Krazoa Spirit 2 Returned", "Bring the second Krazoa Spirit to Krazoa Palace.", -1, 0},
    {10, "Krazoa Spirit 3 Returned", "Bring the third Krazoa Spirit to Krazoa Palace.", -1, 0},
    {11, "Krazoa Spirit 4 Returned", "Bring the fourth Krazoa Spirit to Krazoa Palace.", -1, 0},
    {12, "Krazoa Spirit 5 Returned", "Bring the fifth Krazoa Spirit to Krazoa Palace.", -1, 0},
    {13, "Krazoa Spirit 6 Returned", "Bring the last Krazoa Spirit to Krazoa Palace.", -1, 0},
    {30, "50% Complete", "Get halfway through the game.", -1, 0},
    {31, "100% Complete", "Do everything there is to do.", -1, 0},
    {-1, "BOSSES", "", -1, 0},
    {18, "Defeat Galdon", "Beat the boss of DarkIce Mines.", -1, 0},
    {19, "Defeat the RedEye King", "Beat the boss of the Walled City.", -1, 0},
    {20, "Defeat Drakor", "Beat the boss of Dragon Rock.", -1, 0},
    {21, "Defeat Andross", "Beat the final boss.", -1, 0},
    {32, "Defeat Andross on Hard Mode", "Beat the final boss with Hard Mode on.", -1, 0},
    {-1, "POWERS AND ITEMS", "", -1, 0},
    {1, "Fire Blaster", "Learn this staff power.", -1, 0},
    {2, "Ground Quake", "Learn this staff power.", -1, 0},
    {3, "Freeze Blast", "Learn this staff power.", -1, 0},
    {4, "SharpClaw Disguise", "Learn this staff power.", -1, 0},
    {5, "Staff Booster", "Learn this staff power.", -1, 0},
    {6, "Portal Opener", "Learn this staff power.", -1, 0},
    {7, "Super Quake", "Learn this staff power.", -1, 0},
    {46, "Master of the Staff", "Learn all seven staff powers.", -1, 0},
    {24, "Magic Upgrade", "Raise your magic to 50.", -1, 0},
    {47, "Full of Magic", "Raise your magic all the way to 100.", -1, 0},
    {25, "7 Hearts", "Raise your health to seven hearts.", -1, 0},
    {35, "Light in the Dark", "Get the Firefly Lantern.", -1, 0},
    {36, "Hot Breath", "Teach Tricky the Flame command.", -1, 0},
    {44, "Zoom In", "Get the High Definition Display Device.", -1, 0},
    {22, "200 Scarab Bag", "Get the biggest scarab bag.", -1, 0},
    {23, "Hold 200 Scarabs", "Carry 200 scarabs at once.", -1, 0},
    {45, "Never Lost", "Get all 12 maps.", -1, 0},
    {26, "Find All 9 Cheat Tokens", "Find every Cheat Token.", -1, 0},
    {-1, "CHALLENGES", "", -1, 0},
    {42, "Ring Racer", "Win the Silver Ring race in the Walled City.", -1, 0},
    {27, "Defeat 100 Enemies", "", 0, 100},
    {28, "Defeat 500 Enemies", "", 0, 500},
    {48, "Defeat 1,000 Enemies", "", 0, 1000},
    {49, "Close Call", "Defeat an enemy with half a heart or less left.", -1, 0},
    {50, "Barrel Roll", "Roll or dodge 250 times.", 3, 250},
    {29, "Feed Tricky 25 Times", "", 2, 25},
    {58, "Survivor", "Defeat 100 enemies in a row without dying.", 6, 100},
    {52, "Untouchable", "Defeat 10 enemies in a row without getting hurt.", -1, 0},
    {53, "Triple Threat", "Defeat 3 enemies within 10 seconds.", -1, 0},
    {62, "Glutton for Punishment", "Defeat 25 enemies on Hard Mode without closing the game.", -1, 0},
    {60, "Comeback Kid", "Go from half a heart back to full health.", -1, 0},
    {54, "Big Spender", "Spend 500 scarabs.", 4, 500},
    {61, "Flat Broke", "Spend your very last scarab.", -1, 0},
    {-1, "JUST FOR FUN", "", -1, 0},
    {55, "Second Hero", "Play as Krystal.", -1, 0},
    {57, "No Place Like Sauria", "Play for 10 hours. Counted in minutes.", 5, 600},
    {56, "Night Shift", "Play between 2 and 4 in the morning.", -1, 0},
    {59, "Shutterbug", "Save 25 pictures in photo mode.", 7, 25},
    {51, "Say Cheese", "Save a picture in photo mode.", -1, 0},
    {33, "Die for the First Time", "It happens to everyone.", -1, 0},
    {-1, "THE LAST ONE", "", -1, 0},
    {63, "Platinum", "Unlock every other trophy.", -1, 0},
};
constexpr int kPlatinum = 63;
constexpr int trophy_total() { int n = 0; for (const Trophy& t : kTrophies) n += t.id >= 0 ? 1 : 0; return n; }
static_assert(trophy_total() == kTrophyCount);
} // namespace
int trophies_got(unsigned long long mask) {
  int n = 0;
  for (int i = 0; i < kTrophyCount; ++i) n += (mask >> i) & 1ull ? 1 : 0;
  return n;
}
void trophy_rows(std::vector<Row>& rows, bool paused) {
  unsigned long long mask = 0;
  int counters[8]{};
  if (FILE* f = std::fopen((gUserDir + "/achievements.dat").c_str(), "r")) {
    if (std::fscanf(f, "%llx", &mask) != 1) mask = 0;
    for (int& c : counters) if (std::fscanf(f, "%d", &c) != 1) { c = 0; break; }
    std::fclose(f);
  }
  rows.push_back(row_header(std::to_string(trophies_got(mask)) + " / " + std::to_string(kTrophyCount) + " UNLOCKED"));
  if (paused) rows.push_back(row_note("Paused: cheats are on. Trophies don't unlock while you use them.", true));
  else rows.push_back(row_note("Pick one you've unlocked to see it again. Trophies don't unlock while cheats or Unlock All Abilities are on."));
  for (const Trophy& t : kTrophies) {
    if (t.id < 0) { rows.push_back(row_header(t.name)); continue; }
    const bool got = (mask >> t.id) & 1ull;
    Row r = row_action(t.name, "UNLOCKED", [id = t.id](int) { trophy_replay(id); });
    r.hint = t.how;
    r.warn = got;
    if (!got) {
      r.locked = true;
      r.valueText = t.target > 0 ? std::to_string(std::min(counters[t.counter], t.target)) + " / " + std::to_string(t.target) : "LOCKED";
      r.lockMsg = "Not unlocked yet";
    }
    rows.push_back(r);
  }
}
unsigned long long trophies_mask() {
  unsigned long long mask = 0;
  if (FILE* f = std::fopen((gUserDir + "/achievements.dat").c_str(), "r")) {
    if (std::fscanf(f, "%llx", &mask) != 1) mask = 0;
    std::fclose(f);
  }
  return mask;
}
namespace {
struct TrophyPop { int id; std::string name, how; };  // id -1 = several at once
std::vector<TrophyPop> sAchQueue;
double sAchNextPoll = 0, sAchShownAt = -100;
TrophyPop sAchNow;
std::string sAchTally;
bool sAchPrimed = false;
constexpr double kPopTime = 5.6;
float ease_out(float x) { x = std::clamp(x, 0.f, 1.f); return 1.f - (1.f - x) * (1.f - x) * (1.f - x); }
float ease_back(float x) { x = std::clamp(x, 0.f, 1.f) - 1.f; return 1.f + 2.70158f * x * x * x + 1.70158f * x * x; }
} // namespace
void trophy_replay(int id) {
  for (const Trophy& t : kTrophies) if (t.id == id) { sAchQueue.assign(1, {id, t.name, t.how}); sAchShownAt = -100; }
}
void ach_tick() {
  const double t = now_sec();
  if (sAchNextPoll == 0) sAchNextPoll = t + 3.0;
  if (t < sAchNextPoll) return;
  sAchNextPoll = t + 0.2;
  const unsigned long long mask = fhAchMask();
  const std::string seenText = cfg_str("ach_seen", "");
  unsigned long long seen = seenText.empty() ? 0 : std::strtoull(seenText.c_str(), nullptr, 16);
  if (!sAchPrimed && seenText.empty()) seen = mask;  // first run with an existing save: nothing is "new"
  sAchPrimed = true;
  const unsigned long long fresh = mask & ~seen;
  if (fresh != 0 || seenText.empty()) {
    char b[32];
    std::snprintf(b, sizeof(b), "%llx", mask | seen);
    cfg_set_str("ach_seen", b);
  }
  if (fresh == 0) return;
  const int count = trophies_got(fresh);
  if (count > 3) sAchQueue.push_back({-1, std::to_string(count) + " Trophies", "See them all in the Trophies tab."});
  for (const Trophy& tr : kTrophies)
    if (tr.id >= 0 && ((fresh >> tr.id) & 1ull) && (count <= 3 || tr.id == kPlatinum)) sAchQueue.push_back({tr.id, tr.name, tr.how});
}
// The medal bursts in at the middle of the screen's top edge, then slides left as the plate unrolls behind it.
void draw_achievement(float u) {
  const double t = now_sec();
  if (!sAchQueue.empty() && t - sAchShownAt > kPopTime + 0.2) {
    sAchNow = sAchQueue.front();
    sAchQueue.erase(sAchQueue.begin());
    sAchShownAt = t;
    // The launcher reads the file: asking the game would make it load its settings before they are final.
    sAchTally = std::to_string(trophies_got(launcher_active() ? trophies_mask() : fhAchMask())) + " / " + std::to_string(kTrophyCount);
    if (!launcher_active()) fhPcTrophySound();
  }
  const float e = static_cast<float>(t - sAchShownAt);
  if (e < 0.f || e > kPopTime || sAchNow.name.empty()) return;
  const bool plat = sAchNow.id == kPlatinum;
  const int cr = plat ? 150 : 255, cg = plat ? 236 : 204, cb = plat ? 255 : 84;
  const auto tint = [&](float a) { return col(cr, cg, cb, static_cast<int>(255.f * std::clamp(a, 0.f, 1.f))); };
  const float out = std::clamp((static_cast<float>(kPopTime) - e) / 0.45f, 0.f, 1.f);  // 1 until the end, then 0
  const float open = ease_out((e - 0.35f) / 0.5f) * ease_out(out), fade = std::min(1.f, out * 2.f);
  ImDrawList* dl = fg();
  const float W = ImGui::GetIO().DisplaySize.x;
  const std::string head = plat ? "PLATINUM TROPHY" : (sAchNow.id < 0 ? "TROPHIES UNLOCKED" : "TROPHY UNLOCKED");
  const std::string& tally = sAchTally;
  const float s1 = 18.f * u, s2 = 32.f * u, s3 = 19.f * u, h = 124.f * u, textX = 124.f * u;
  const float full = textX + std::max({text_w(s2, sAchNow.name), text_w(s3, sAchNow.how), text_w(s1, head) + text_w(s1, tally) + 60.f * u}) + 40.f * u;
  const float w = h + (full - h) * open, y = 34.f * u, cy = y + h * 0.5f;
  const ImVec2 a((W - w) * 0.5f, y), b((W + w) * 0.5f, y + h);
  const ImVec2 c(a.x + h * 0.5f, cy);

  if (open > 0.01f) {
    for (int i = 3; i >= 1; --i) dl->AddRect(ImVec2(a.x - i * 3.f * u, a.y - i * 3.f * u), ImVec2(b.x + i * 3.f * u, b.y + i * 3.f * u), tint(0.10f * open), h * 0.5f, 0, 5.f * u);
    dl->AddRectFilled(a, b, col(8, 14, 20, static_cast<int>(242 * fade)), h * 0.5f);
    dl->AddRect(a, b, tint(0.95f * fade), h * 0.5f, 0, 2.5f * u);
    dl->PushClipRect(ImVec2(a.x + 10.f * u, a.y), ImVec2(b.x - 10.f * u, b.y), true);
    const float ta = ease_out((e - 0.65f) / 0.35f) * fade * open, tx = a.x + textX + (1.f - ta) * 22.f * u;
    const int al = static_cast<int>(255 * ta);
    text_at(dl, s1, ImVec2(tx, y + 20.f * u), tint(ta), head, false);
    text_at(dl, s1, ImVec2(b.x - 40.f * u - text_w(s1, tally), y + 20.f * u), col(170, 184, 190, al), tally, false);
    text_at(dl, s2, ImVec2(tx, y + 43.f * u), col(255, 255, 255, al), sAchNow.name, false);
    if (!sAchNow.how.empty()) text_at(dl, s3, ImVec2(tx, y + 84.f * u), col(176, 192, 198, al), sAchNow.how, false);
    const float sw = (e - 1.05f) / 0.7f;  // a band of light runs over the plate
    if (sw > 0.f && sw < 1.f) {
      const float sx = a.x + (w + 160.f * u) * sw - 80.f * u;
      for (int i = 0; i < 4; ++i) {
        const float half = (44.f - i * 10.f) * u;
        dl->AddQuadFilled(ImVec2(sx - half + 26.f * u, y + 3.f * u), ImVec2(sx + half + 26.f * u, y + 3.f * u), ImVec2(sx + half - 26.f * u, y + h - 3.f * u),
                          ImVec2(sx - half - 26.f * u, y + h - 3.f * u), col(255, 255, 255, 16));
      }
    }
    dl->PopClipRect();
  }

  // ---- the burst: a ring, turning rays and sparks
  const float pop = ease_back(e / 0.42f) * ease_out(out);
  const float ring = e / 0.6f;
  if (ring < 1.f) dl->AddCircle(c, (30.f + 130.f * ease_out(ring)) * u, tint(0.8f * (1.f - ring)), 64, (9.f * (1.f - ring) + 1.f) * u);
  const float glow = fade * (e < 1.4f ? 1.f : 0.45f + 0.15f * std::sin(e * 4.f));
  for (int i = 0; i < 12; ++i) {
    const float ang = i * 0.523599f + e * 0.7f, len = (i % 2 ? 58.f : 74.f) * u * pop;
    dl->AddTriangleFilled(c, ImVec2(c.x + std::cos(ang - 0.11f) * len, c.y + std::sin(ang - 0.11f) * len),
                          ImVec2(c.x + std::cos(ang + 0.11f) * len, c.y + std::sin(ang + 0.11f) * len), tint(0.22f * glow));
  }
  const int sparks = plat ? 70 : 34;
  for (int i = 0; i < sparks; ++i) {
    const float r1 = std::fmod(i * 0.61803f, 1.f), r2 = std::fmod(i * 0.75488f + 0.3f, 1.f), life = 0.8f + 0.9f * r2;
    const float st = e - 0.10f - (plat ? r2 * 0.9f : 0.f), k = st / life;
    if (k <= 0.f || k >= 1.f) continue;
    const float ang = r1 * 6.28319f, d = (70.f + 170.f * r2) * u * ease_out(k);
    const ImVec2 p(c.x + std::cos(ang) * d, c.y + std::sin(ang) * d * 0.8f + 120.f * u * k * k);
    const float sz = (4.5f - 3.f * k) * u;
    dl->AddQuadFilled(ImVec2(p.x, p.y - sz * 1.6f), ImVec2(p.x + sz, p.y), ImVec2(p.x, p.y + sz * 1.6f), ImVec2(p.x - sz, p.y),
                      i % 3 == 0 ? col(255, 255, 255, static_cast<int>(230 * (1.f - k))) : tint(1.f - k));
  }

  // ---- the medal: a rim and a star with lit and shaded sides, spinning in like a coin
  const float R = 46.f * u * std::max(0.f, pop);
  if (R < 1.f) return;
  dl->AddCircleFilled(c, R, col(cr / 4, cg / 4, cb / 4 + 6, static_cast<int>(255 * fade)), 48);
  dl->AddCircle(c, R, tint(fade), 48, 4.f * u);
  dl->AddCircle(c, R * 0.84f, tint(0.45f * fade), 48, 1.5f * u);
  const float spin = e < 1.1f ? std::fabs(std::cos((1.1f - e) / 1.1f * 9.42478f)) : 1.f;
  ImVec2 pts[10];
  for (int i = 0; i < 10; ++i) {
    const float r = R * (i % 2 == 0 ? 0.70f : 0.30f), ang = -1.5708f + i * 0.628318f;
    pts[i] = ImVec2(c.x + std::cos(ang) * r * std::max(0.08f, spin), c.y + std::sin(ang) * r);
  }
  for (int i = 0; i < 10; ++i) {
    const float m = i % 2 == 0 ? 1.f : 0.68f;
    dl->AddTriangleFilled(c, pts[i], pts[(i + 1) % 10], col(static_cast<int>(cr * m), static_cast<int>(cg * m), static_cast<int>(cb * m), static_cast<int>(255 * fade)));
  }
}

// ---------------------------------------------------------------- images
bool png_decode(const std::vector<unsigned char>& f, std::vector<unsigned char>& rgba, int& w, int& h) {
  static const unsigned char sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  if (f.size() < 33 || std::memcmp(f.data(), sig, 8) != 0) return false;
  auto be32 = [&](size_t p) {
    return (static_cast<unsigned>(f[p]) << 24) | (f[p + 1] << 16) | (f[p + 2] << 8) | f[p + 3];
  };
  int depth = 0, type = 0, interlace = 0;
  std::vector<unsigned char> idat;
  for (size_t p = 8; p + 12 <= f.size();) {
    const unsigned len = be32(p);
    if (p + 12 + len > f.size()) return false;
    if (std::memcmp(&f[p + 4], "IHDR", 4) == 0 && len >= 13) {
      w = static_cast<int>(be32(p + 8));
      h = static_cast<int>(be32(p + 12));
      depth = f[p + 16];
      type = f[p + 17];
      interlace = f[p + 20];
    } else if (std::memcmp(&f[p + 4], "IDAT", 4) == 0) {
      idat.insert(idat.end(), f.begin() + p + 8, f.begin() + p + 8 + len);
    } else if (std::memcmp(&f[p + 4], "IEND", 4) == 0) {
      break;
    }
    p += 12 + len;
  }
  const int ch = type == 2 ? 3 : (type == 6 ? 4 : (type == 0 ? 1 : (type == 4 ? 2 : 0)));
  if (depth != 8 || ch == 0 || interlace != 0 || w <= 0 || h <= 0 || w > 8192 || h > 8192) return false;
  const size_t stride = static_cast<size_t>(w) * ch;
  std::vector<unsigned char> raw((stride + 1) * h);
  uLongf rawLen = static_cast<uLongf>(raw.size());
  if (uncompress(raw.data(), &rawLen, idat.data(), static_cast<uLong>(idat.size())) != Z_OK || rawLen != raw.size()) return false;
  rgba.resize(static_cast<size_t>(w) * h * 4);
  std::vector<unsigned char> prev(stride, 0), cur(stride);
  for (int y = 0; y < h; ++y) {
    const unsigned char* in = &raw[(stride + 1) * y];
    const int filter = in[0];
    ++in;
    for (size_t i = 0; i < stride; ++i) {
      const int a = i >= static_cast<size_t>(ch) ? cur[i - ch] : 0, b = prev[i];
      const int c = i >= static_cast<size_t>(ch) ? prev[i - ch] : 0;
      int v = in[i];
      switch (filter) {
      case 1: v += a; break;
      case 2: v += b; break;
      case 3: v += (a + b) / 2; break;
      case 4: {
        const int pa = std::abs(b - c), pb = std::abs(a - c), pc = std::abs(a + b - 2 * c);
        v += (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c);
        break;
      }
      default: break;
      }
      cur[i] = static_cast<unsigned char>(v);
    }
    unsigned char* out = &rgba[static_cast<size_t>(y) * w * 4];
    for (int x = 0; x < w; ++x, out += 4) {
      const unsigned char* px = &cur[static_cast<size_t>(x) * ch];
      if (ch >= 3) { out[0] = px[0]; out[1] = px[1]; out[2] = px[2]; out[3] = ch == 4 ? px[3] : 255; }
      else { out[0] = out[1] = out[2] = px[0]; out[3] = ch == 2 ? px[1] : 255; }
    }
    prev.swap(cur);
  }
  return true;
}
Image image_load(const std::string& path) {
  Image img;
  std::vector<unsigned char> file, rgba;
  if (!read_file(path, file) || !png_decode(file, rgba, img.w, img.h)) return Image{};
  img.tex = aurora_imgui_add_texture(static_cast<uint32_t>(img.w), static_cast<uint32_t>(img.h), rgba.data());
  return img;
}
void image_cover(ImDrawList* dl, const Image& img, ImVec2 a, ImVec2 b, ImU32 tint, float zoom, float panX, float panY) {
  if (!img.tex || img.w <= 0 || img.h <= 0) return;
  const float boxAspect = (b.x - a.x) / std::max(1.f, b.y - a.y), imgAspect = static_cast<float>(img.w) / img.h;
  float uw = 1.f, vh = 1.f;
  if (imgAspect > boxAspect) uw = boxAspect / imgAspect;
  else vh = imgAspect / boxAspect;
  uw /= zoom;
  vh /= zoom;
  const float u0 = (1.f - uw) * std::clamp(panX, 0.f, 1.f), v0 = (1.f - vh) * std::clamp(panY, 0.f, 1.f);
  dl->AddImage(img.tex, a, b, ImVec2(u0, v0), ImVec2(u0 + uw, v0 + vh), tint);
}

// ---------------------------------------------------------------- stats overlay
namespace {
std::atomic<int> sCpuPct{-1}, sGpuPct{-1}, sGpuTemp{-1}, sRamMb{-1}, sBatPct{-1}, sGpuMhz{-1}, sVramMb{-1};
std::atomic<bool> sStatsRunning{false};
#ifdef _WIN32
unsigned long long ft64(const FILETIME& f) { return (static_cast<unsigned long long>(f.dwHighDateTime) << 32) | f.dwLowDateTime; }
struct NvUtil { unsigned gpu, memory; };
struct NvMem { unsigned long long total, free, used; };
void stats_thread() {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
  // NVIDIA: nvml.dll gives load, temperature and clock. Other cards: the Windows "GPU Engine" counters give load.
  typedef int (*NvInit)(void);
  typedef int (*NvHandle)(unsigned, void**);
  typedef int (*NvUtilFn)(void*, NvUtil*);
  typedef int (*NvTempFn)(void*, int, unsigned*);
  typedef int (*NvClockFn)(void*, int, unsigned*);
  typedef int (*NvMemFn)(void*, NvMem*);
  void* nvDev = nullptr;
  NvUtilFn nvUtil = nullptr;
  NvTempFn nvTemp = nullptr;
  NvClockFn nvClock = nullptr;
  NvMemFn nvMem = nullptr;
  if (HMODULE nv = LoadLibraryA("nvml.dll")) {
    const auto init = reinterpret_cast<NvInit>(reinterpret_cast<void*>(GetProcAddress(nv, "nvmlInit_v2")));
    const auto handle = reinterpret_cast<NvHandle>(reinterpret_cast<void*>(GetProcAddress(nv, "nvmlDeviceGetHandleByIndex_v2")));
    if (init && handle && init() == 0 && handle(0, &nvDev) == 0 && nvDev) {
      nvUtil = reinterpret_cast<NvUtilFn>(reinterpret_cast<void*>(GetProcAddress(nv, "nvmlDeviceGetUtilizationRates")));
      nvTemp = reinterpret_cast<NvTempFn>(reinterpret_cast<void*>(GetProcAddress(nv, "nvmlDeviceGetTemperature")));
      nvClock = reinterpret_cast<NvClockFn>(reinterpret_cast<void*>(GetProcAddress(nv, "nvmlDeviceGetClockInfo")));
      nvMem = reinterpret_cast<NvMemFn>(reinterpret_cast<void*>(GetProcAddress(nv, "nvmlDeviceGetMemoryInfo")));
    } else {
      nvDev = nullptr;
    }
  }
  PDH_HQUERY query = nullptr;
  PDH_HCOUNTER counter = nullptr;
  if (!nvDev && PdhOpenQueryA(nullptr, 0, &query) == ERROR_SUCCESS) {
    if (PdhAddEnglishCounterA(query, "\\GPU Engine(*engtype_3D)\\Utilization Percentage", 0, &counter) != ERROR_SUCCESS) counter = nullptr;
    PdhCollectQueryData(query);
  }
  FILETIME idle0{}, kern0{}, user0{};
  GetSystemTimes(&idle0, &kern0, &user0);
  while (sStatsRunning.load()) {
    Sleep(500);
    FILETIME idle{}, kern{}, user{};
    if (GetSystemTimes(&idle, &kern, &user)) {
      const unsigned long long di = ft64(idle) - ft64(idle0);
      const unsigned long long dt = (ft64(kern) - ft64(kern0)) + (ft64(user) - ft64(user0));
      if (dt > 0) sCpuPct = static_cast<int>(100 - di * 100 / dt);
      idle0 = idle; kern0 = kern; user0 = user;
    }
    PROCESS_MEMORY_COUNTERS pmc{};
    pmc.cb = sizeof(pmc);
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) sRamMb = static_cast<int>(pmc.WorkingSetSize / (1024 * 1024));
    SYSTEM_POWER_STATUS ps{};
    if (GetSystemPowerStatus(&ps) && ps.BatteryFlag != 128 && ps.BatteryFlag != 255 && ps.BatteryLifePercent <= 100)
      sBatPct = ps.BatteryLifePercent;
    if (nvDev) {
      NvUtil util{};
      unsigned v = 0;
      NvMem mem{};
      if (nvUtil && nvUtil(nvDev, &util) == 0) sGpuPct = static_cast<int>(util.gpu);
      if (nvTemp && nvTemp(nvDev, 0, &v) == 0) sGpuTemp = static_cast<int>(v);
      if (nvClock && nvClock(nvDev, 0, &v) == 0) sGpuMhz = static_cast<int>(v);
      if (nvMem && nvMem(nvDev, &mem) == 0) sVramMb = static_cast<int>(mem.used / (1024 * 1024));
    } else if (counter) {
      PdhCollectQueryData(query);
      DWORD size = 0, count = 0;
      if (PdhGetFormattedCounterArrayA(counter, PDH_FMT_DOUBLE, &size, &count, nullptr) == static_cast<PDH_STATUS>(PDH_MORE_DATA) && size > 0) {
        std::vector<unsigned char> buf(size);
        auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_A*>(buf.data());
        if (PdhGetFormattedCounterArrayA(counter, PDH_FMT_DOUBLE, &size, &count, items) == ERROR_SUCCESS) {
          double sum = 0;
          for (DWORD i = 0; i < count; ++i) sum += items[i].FmtValue.doubleValue;
          sGpuPct = static_cast<int>(std::clamp(sum, 0.0, 100.0));
        }
      }
    }
  }
}
#endif
} // namespace
void stats_start() {
#ifdef _WIN32
  if (sStatsRunning.exchange(true)) return;
  std::thread(stats_thread).detach();
#endif
}
void draw_stats(float u, float yOffset) {
  const bool any = cfg("show_fps", 0) || cfg("show_ft", 0) || cfg("show_gpu", 0) || cfg("show_cpu", 0) || cfg("show_temp", 0) ||
                   cfg("show_ram", 0) || cfg("show_bat", 0);
  if (!any) return;
  if (cfg("show_gpu", 0) || cfg("show_cpu", 0) || cfg("show_temp", 0) || cfg("show_ram", 0) || cfg("show_bat", 0)) stats_start();
  struct Seg {
    std::string text;
    ImU32 color;
  };
  std::vector<Seg> segs;
  const ImU32 good = col(96, 150, 255), mid = col(255, 200, 84), bad = col(255, 96, 96), plain = col(232, 238, 244);
  // Smoothed frame time so the numbers are readable.
  static float sUs = 0;
  static double sShownAt = 0;
  static float sShownUs = 0;
  const uint32_t us = fh_aurora_get_us();
  const float keep = gFhHighRate ? fhPowDt(0.9f) : 0.9f, take = gFhHighRate ? 1.0f - keep : 0.1f;
  if (us > 0) sUs = sUs <= 0 ? static_cast<float>(us) : sUs * keep + us * take;
  if (now_sec() - sShownAt > 0.5) { sShownAt = now_sec(); sShownUs = sUs; }
  char b[64];
  if (sShownUs > 0) {
    const float fps = 1000000.f / sShownUs;
    if (cfg("show_fps", 0)) {
      std::snprintf(b, sizeof(b), "%.0f FPS", fps);
      segs.push_back({b, fps >= 55.f ? good : (fps >= 40.f ? mid : bad)});
    }
    if (cfg("show_ft", 0)) {
      std::snprintf(b, sizeof(b), "%.1f ms", sShownUs / 1000.f);
      segs.push_back({b, plain});
    }
  }
  if (cfg("show_cpu", 0) && sCpuPct.load() >= 0) {
    std::snprintf(b, sizeof(b), "CPU %d%%", sCpuPct.load());
    segs.push_back({b, sCpuPct.load() >= 90 ? bad : (sCpuPct.load() >= 70 ? mid : plain)});
  }
  if (cfg("show_gpu", 0) && sGpuPct.load() >= 0) {
    if (sGpuMhz.load() > 0) std::snprintf(b, sizeof(b), "GPU %d%% %dMHz", sGpuPct.load(), sGpuMhz.load());
    else std::snprintf(b, sizeof(b), "GPU %d%%", sGpuPct.load());
    segs.push_back({b, sGpuPct.load() >= 90 ? bad : (sGpuPct.load() >= 70 ? mid : plain)});
  }
  if (cfg("show_temp", 0) && sGpuTemp.load() >= 0) {
    std::snprintf(b, sizeof(b), "%d\xC2\xB0""C", sGpuTemp.load());
    segs.push_back({b, sGpuTemp.load() >= 80 ? bad : plain});
  }
  if (cfg("show_ram", 0) && sRamMb.load() >= 0) {
    if (sVramMb.load() >= 0) std::snprintf(b, sizeof(b), "RAM %dMB  VRAM %dMB", sRamMb.load(), sVramMb.load());
    else std::snprintf(b, sizeof(b), "RAM %dMB", sRamMb.load());
    segs.push_back({b, plain});
  }
  if (cfg("show_bat", 0) && sBatPct.load() >= 0) {
    std::snprintf(b, sizeof(b), "BAT %d%%", sBatPct.load());
    segs.push_back({b, sBatPct.load() <= 15 ? bad : plain});
  }
  if (segs.empty()) return;
  static const float sizes[] = {17.f, 21.f, 27.f};
  const float size = sizes[clampi(cfg("stat_size", 1), 0, 2)] * u;
  const std::string sep = "  \xC2\xB7  ";
  float total = 0;
  for (size_t i = 0; i < segs.size(); ++i) total += text_w(size, segs[i].text) + (i ? text_w(size, sep) : 0.f);
  ImGuiIO& io = ImGui::GetIO();
  const int pos = clampi(cfg("stat_pos", 0), 0, 3);
  const float m = 12.f * u, padX = 10.f * u, padY = 5.f * u;
  const float x = (pos == 1 || pos == 3) ? io.DisplaySize.x - m - total - padX : m + padX;
  const float y = (pos >= 2) ? io.DisplaySize.y - m - size - padY : m + padY + yOffset;
  ImDrawList* dl = fg();
  dl->AddRectFilled(ImVec2(x - padX, y - padY), ImVec2(x + total + padX, y + size + padY), col(0, 0, 0, 120), 6.f * u);
  float cx = x;
  for (size_t i = 0; i < segs.size(); ++i) {
    if (i) { text_at(dl, size, ImVec2(cx, y), col(150, 160, 170), sep); cx += text_w(size, sep); }
    text_at(dl, size, ImVec2(cx, y), segs[i].color, segs[i].text);
    cx += text_w(size, segs[i].text);
  }
}

} // namespace fhpc
#endif
