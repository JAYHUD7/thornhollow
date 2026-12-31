// Thornhollow PC layer: shared declarations (settings, UI kit, input, stats, zip).
#pragma once
#ifndef __ANDROID__

#include <aurora/aurora.h>
#include <aurora/gfx.h>
#include <aurora/imgui.h>
#include <aurora/input.hpp>
#include <SDL3/SDL.h>
#include <nlohmann/json.hpp>

#include <functional>
#include <map>
#include <string>
#include <vector>

extern "C" {
#define FH_NAT(name) Java_dev_foxhollow_android_FoxhollowActivity_##name
#define FH_PHOTO(name) Java_dev_foxhollow_android_PhotoMode_##name
void FH_NAT(nativeSetRenderScale)(void*, void*, float);
void FH_NAT(nativeSetUpscaler)(void*, void*, int);
void FH_NAT(nativeSetAniso)(void*, void*, int);
void FH_NAT(nativeSetScreenFilter)(void*, void*, int);
void FH_NAT(nativeSetFilterStrength)(void*, void*, int);
void FH_NAT(nativeSetFilter2)(void*, void*, int, int);
void FH_NAT(nativeSetScreenStyle)(void*, void*, int);
void FH_NAT(nativeSetKrystalSwap)(void*, void*, int);
void FH_NAT(nativeSetHdTextures)(void*, void*, int);
void FH_NAT(nativeSetCustomTextures)(void*, void*, int);
void FH_NAT(nativeSetRumble)(void*, void*, int);
void FH_NAT(nativeQuickRequest)(void*, void*, int);
int FH_NAT(nativeQuickResult)(void*, void*);
long long FH_NAT(nativeQuickSaveTime)(void*, void*);
int FH_NAT(nativeUnlockAllState)(void*, void*);
int FH_NAT(nativeUnlockAllMark)(void*, void*);
void FH_NAT(nativeCMenuButton)(void*, void*);
void FH_NAT(nativeSetMoonHeld)(void*, void*, int);
void FH_NAT(nativeSetGyro)(void*, void*, int, float, float, float);
void FH_PHOTO(nativeSet)(void*, void*, int);
int FH_PHOTO(nativeState)(void*, void*);
void FH_PHOTO(nativeInput)(void*, void*, int, float);
void FH_PHOTO(nativeDrag)(void*, void*, float, float);
void FH_PHOTO(nativeNudge)(void*, void*, float, float, float);
void FH_PHOTO(nativeReset)(void*, void*);
void FH_PHOTO(nativeFilter)(void*, void*, int);
float FH_PHOTO(nativeFov)(void*, void*);
void aurora_fh_capture(const char* path);
void aurora_fh_capture_writer(int (*writer)(const char*, const unsigned char*, unsigned, unsigned, unsigned, int));
int aurora_fh_capture_state(void);
uint32_t fh_aurora_get_us(void);
void fhPcSetPhysPad(unsigned int mask, int en);
void fhPcSetPhysIsolate(int on);
void fhPcSetPhysStick(int x, int y);
void fhAdpfReportFrame(int64_t workNs);
void fhConfigReload(void);
void fhUiInit(void);
extern const unsigned char gFoxhollowSplashFont[];
extern const size_t gFoxhollowSplashFontSize;
}

namespace fhpc {
using json = nlohmann::json;

// ---- settings (userdata/thornhollow.cfg) -------------------------------------------------
extern std::string gUserDir;  // forward slashes, no trailing slash
extern std::string gBaseDir;  // folder of the exe, with trailing slash
int cfg(const std::string& key, int def);
void cfg_set(const std::string& key, int value);
std::string cfg_str(const std::string& key, const std::string& def);
void cfg_set_str(const std::string& key, const std::string& value);
void cfg_erase_prefix(const std::string& prefix);
int clampi(int v, int lo, int hi);
double now_sec();
bool file_exists(const std::string& path);
long long file_size(const std::string& path);
bool read_file(const std::string& path, std::vector<unsigned char>& out);
bool write_file_atomic(const std::string& path, const void* data, size_t size);
void remove_tree(const std::string& path);

// ---- amethyst_live.cfg: the 40 values the game polls ------------------------------------------
int am(int slot);
void am_set(int slot, int value);
void am_write();
bool extra_options();

// ---- mod_config.json and mods ------------------------------------------------------------------
json modcfg_get(const char* mod, const char* key, const json& def);
void modcfg_set(const char* mod, const char* key, const json& value);
bool mod_present(const char* id);
bool mod_enabled(const char* id);
void mod_set_enabled(const char* id, bool on);

// ---- things applied to the running game ---------------------------------------------------------
float auto_scale();
void apply_scale();
int upscaler_support();  // bit 0: DLSS, bit 1: FSR
int upscaler_kind();     // what is really in use: 0 off, 1 DLSS, 2 FSR
void upscaler_tick();
void apply_fullscreen();
void apply_filters();
void apply_audio();                     // AUDIO tab volumes (live)
void apply_all_live();
void apply_hud_spread();
void apply_hdr();                       // HDR and Smoother Skies & Fog (live)
void apply_enhance();
void apply_fps();                       // frame rate: 60 to 240 (live)
float display_hz();                     // refresh rate of the screen the game is on (0 if unknown)
int fps_limit(long long* periodNs);     // the limit the "fps_rate" setting resolves to
int fps_default();                      // starting choice, from the older "fps120" setting
std::vector<std::string> fps_options(); // labels for the Frame Rate row
float refl_strength(int which, int index);
extern const float kScales[10];
extern const int kAniso[5];
extern const int kRumble[4];
extern const char* const kFilterNames[21];
constexpr int kFilterCount = 21;

// ---- environment for the game (FOXHOLLOW_*) ------------------------------------------------------
void apply_env(bool firstTime);
void env_export_ours();   // before starting a copy of the game: tells it which variables it may overwrite
std::string disc_path();          // chosen disc, or "" if none found
std::string disc_problem(const std::string& path);  // "" when the file looks like a usable disc
void write_controls_json();

// ---- input, polled from SDL -----------------------------------------------------------------------
struct Pad {
  bool b[SDL_GAMEPAD_BUTTON_COUNT] = {};
  float lx = 0, ly = 0, rx = 0, ry = 0, lt = 0, rt = 0;
  bool connected = false;
  std::string name;
};
extern Pad gPad, gPadPrev;
void poll_input();
bool pad_down(SDL_GamepadButton b);
bool pad_hit(SDL_GamepadButton b);
bool pad_released(SDL_GamepadButton b);
bool key_down(SDL_Scancode k);
bool key_hit(SDL_Scancode k);
int any_pad_hit();          // SDL_GamepadButton pressed this frame, or -1; triggers = 100 (left) / 101 (right)
// Mouse and keyboard (fhpc_kbm.cpp)
struct KeyBind {
  const char* name;
  const char* label;
  int def;            // scancode, or -(mouse button + 1); -7 / -8 = wheel up / down
  int noSide;         // the layout for a mouse without side buttons
  const char* hint;   // everything this key does, shown on the page
  bool keyOnly;       // Thornhollow's own keys: a keyboard key, not a mouse button
};
extern const KeyBind kKeyBinds[];
extern const int kKeyBindCount;
bool ui_capturing();         // a menu, photo mode or the launcher has the input
bool kbm_active();           // mouse and keyboard were used last
void kbm_reload();
int kbm_index(const char* name);
int kbm_code(int i);         // the key an action really has now (0 = none); two actions never share one
std::string kbm_name(const char* bind);          // its name for on-screen text
void kbm_rebind(int i, std::function<void()> after = nullptr);  // asks for the key; a used one is swapped, never doubled
int kbm_layout();            // 0 = mouse with side buttons, 1 = without, 2 = the player's own
void kbm_set_layout(int which);
bool bind_hit(const char* name);   // for the keyOnly actions
bool bind_held(const char* name);
void kbm_event(const aurora::input::InputEvent& e);
aurora::input::PointerMode kbm_pointer();
std::string kbm_code_name(int code);
std::vector<std::string> kbm_sens_options();
int any_mouse_hit();         // mouse button or wheel used this frame as a key code (-2 = left ...), or 0
int any_key_hit();          // SDL_Scancode pressed this frame, or 0
const char* pad_button_label(int button);
const char* native_button_id(int button);  // controls.json name ("south", "lefttrigger", ...)
void gyro_tick();

// ---- toast ---------------------------------------------------------------------------------------
void toast(const std::string& text, double seconds = 2.5);

// ---- UI kit -----------------------------------------------------------------------------------------
struct Row {
  enum Kind { Header, Note, Choice, Action, Space } kind = Note;
  std::string label;
  std::string hint;                  // small grey line under the label (launcher rows)
  std::vector<std::string> options;
  int value = 0;
  std::function<void(int)> set;      // Choice: new index. Action: called with 0.
  std::string valueText;             // Action rows and locked rows
  bool locked = false;
  std::string lockMsg;
  bool full = false;                 // spans both columns
  bool warn = false;                 // amber note
  bool accent = false;               // Action drawn as a primary button
  // layout (filled while drawing)
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
Row row_header(const std::string& text);
Row row_note(const std::string& text, bool warn = false);
Row row_upscaler(std::function<void()> after);
void rows_hdr(std::vector<Row>& rows);
Row row_upscale_quality(std::function<void()> after);
Row row_choice(const std::string& label, std::vector<std::string> options, int value, std::function<void(int)> set);
Row row_action(const std::string& label, const std::string& valueText, std::function<void(int)> run);
Row row_cfg(const std::string& label, const std::string& key, int def, std::vector<std::string> options,
            std::function<void(int)> after = nullptr);
extern const std::vector<std::string> kOffOn;

struct Nav {
  bool up = false, down = false, left = false, right = false;
  bool accept = false, back = false;
  bool tabPrev = false, tabNext = false;
  bool x = false, y = false;
  bool acceptHeld = false;
};
Nav read_nav();

// A scrolling two-column list of rows with focus, dropdowns and mouse support.
struct List {
  std::vector<Row> rows;
  int focus = 0;
  float scroll = 0;
  int dropRow = -1, dropSel = 0;
  float dropScroll = 0;
  bool twoColumns = true;
  bool edgeLeft = false;             // set for one frame: "left" was pressed with nothing to the left
  bool changed = false;              // set for one frame: a row was activated or changed
  int seenFocus = -1;
  float contentH = 0;
  float rowScale = 1.f;
  void reset() { focus = 0; scroll = 0; dropRow = -1; seenFocus = -1; }
  void fix_focus();
  void move(int dx, int dy);
  void activate(int index);
  // Handles input + draws inside the rectangle. Returns true while a dropdown is open (the caller should then
  // ignore "back").
  bool run(const Nav& nav, float x, float y, float w, float h, float unit);
};

struct Theme {
  ImU32 accent, accentDim, panel, panelEdge, text, textDim, rowFocus, rowHover, warn;
  ImU32 accentHi = IM_COL32(110, 190, 255, 255);  // the accent under the mouse / focus
  ImU32 line = IM_COL32(64, 152, 232, 255);       // thin borders and rules (drawn with their own alpha)
  ImU32 value = IM_COL32(0xFA, 0xCC, 0x15, 255);  // setting values and the focus frame
  ImU32 hover = IM_COL32(40, 54, 64, 220);        // a row under the mouse
};
extern Theme gTheme;
inline ImU32 with_alpha(ImU32 c, int a) { return (c & ~IM_COL32_A_MASK) | (static_cast<ImU32>(a) << IM_COL32_A_SHIFT); }
extern bool gPdaStyle;  // draw lists and text like the Android in-game menu (bold monospace, yellow values)
ImFont* font();
ImFont* font_big();
void ui_init_fonts();
struct Image {
  ImTextureID tex = 0;
  int w = 0, h = 0;
};
bool png_decode(const std::vector<unsigned char>& file, std::vector<unsigned char>& rgba, int& w, int& h);
Image image_load(const std::string& path);
void image_cover(ImDrawList* dl, const Image& img, ImVec2 a, ImVec2 b, ImU32 tint, float zoom = 1.f, float panX = 0.5f,
                 float panY = 0.5f);
void draw_toast(float unit);
void ach_tick();
void draw_achievement(float unit);
void trophy_replay(int id);  // shows the pop-up again
bool launcher_active();
unsigned long long trophies_mask();
constexpr int kTrophyCount = 64;  // the save file has 64 bits, so this is full
int trophies_got(unsigned long long mask);
// The whole list, for the launcher and the in-game tab.
void trophy_rows(std::vector<Row>& rows, bool paused);
void stats_start();
ImU32 col(int r, int g, int b, int a = 255);
void text_at(ImDrawList* dl, float size, ImVec2 pos, ImU32 color, const std::string& text, bool shadow = true);
float text_w(float size, const std::string& text);
bool button(ImDrawList* dl, const std::string& label, ImVec2 a, ImVec2 b, float size, bool primary, bool focused);
bool mouse_in(ImVec2 a, ImVec2 b);
bool mouse_clicked();

// Modal popups shared by the launcher and the in-game menu. Each returns true while it is open.
void capture_key(const std::string& title, const std::string& hint, std::function<void(int, int)> done);  // listens at once; 1 = key, 3 = clear
void capture_open(const std::string& title, bool keyboard, const std::string& defaultLabel, const std::string& clearLabel,
                  std::function<void(int result, int code)> done);  // result: 0 cancel, 1 bound(code), 2 default, 3 clear
void confirm_open(const std::string& title, const std::string& body, const std::string& yes, bool hold,
                  std::function<void()> onYes);
bool modal_run(const Nav& nav, float unit);
bool modal_active();

// ---- stats overlay (FPS, frame time, GPU, CPU, temperature, RAM, battery) -----------------------------
void draw_stats(float unit, float yOffset);

// ---- zip (saves backup, custom texture pack) -----------------------------------------------------------
struct ZipEntry {
  std::string name;
  std::vector<unsigned char> data;
};
bool zip_write(const std::string& path, const std::vector<ZipEntry>& entries);
bool zip_read(const std::string& path, std::vector<ZipEntry>& out, const std::function<bool(const std::string&)>& want,
              size_t maxFileBytes);

// ---- file dialogs -----------------------------------------------------------------------------------------
void dialog_open(const char* title, const char* filterName, const char* pattern, std::function<void(std::string)> done);
void dialog_save(const char* title, const char* filterName, const char* pattern, const std::string& defaultName,
                 std::function<void(std::string)> done);
void dialog_pump();  // delivers finished dialogs on the main thread

// ---- updates (launcher) ---------------------------------------------------------------------------------------
extern bool gCardReady;  // the memory card file is there and usable
inline constexpr const char* kVersion = "1.3.0";
enum UpdateState { UpNone, UpChecking, UpCurrent, UpAvailable, UpDownloading, UpUnpacking, UpReady, UpFailed };
int update_state();
int update_percent();
long long update_bytes();
std::string update_version();
std::string update_notes();  // the newer version's patch notes as plain lines
std::string update_error();
void update_check();
void update_start();
bool update_install();  // true: the new version is starting, close this one

// ---- shared actions ------------------------------------------------------------------------------------------
std::string saves_export(const std::string& zipPath);                 // "" on success, else the reason
std::string saves_import(const std::string& zipPath);
std::string custom_pack_import(const std::string& zipPath, int* outCount);
void custom_pack_remove();

// ---- test hook (FOXHOLLOW_PC_TEST=1) -----------------------------------------------------------------------------
extern bool gTestOn;
bool test_next(std::string& outCmd);   // one command when it is time for it
void test_apply_list(List& list, const std::string& cmd);
extern Nav gTestNav;                   // injected navigation for this frame
} // namespace fhpc

#endif
