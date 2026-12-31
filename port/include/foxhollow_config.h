#ifndef FOXHOLLOW_CONFIG_H_
#define FOXHOLLOW_CONFIG_H_

#include <aurora/aurora.h>
#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  FH_SCREEN_STYLE_AUTO = 0,
  FH_SCREEN_STYLE_NARROW,
  FH_SCREEN_STYLE_20X9,
  FH_SCREEN_STYLE_WIDE,
  FH_SCREEN_STYLE_21X9, /* PC only, from here on */
  FH_SCREEN_STYLE_32X9,
  FH_SCREEN_STYLE_MATCH
} FhScreenStyle;

FhScreenStyle fhConfigScreenStyle(void);
int fhConfigScreenStyleIsForced(void);
int fhConfigScreenStyleIsWide(void);
f32 fhConfigDisplayAspect(void);
int fhConfigIsUltrawide(void);  /* wider than 16:9 with the 2D kept in the middle */
f32 fhConfigUiAspect(void);     /* the shape 2D is laid out for */
int fhUiMode(int on);           /* 2D drawing starts (1) / ends (0); returns the old state. Does nothing at 16:9 */
f32 fhUiFullBegin(void);        /* inside 2D drawing: the next draw covers the whole screen */
void fhUiFullEnd(f32 old);
void fhUiAnchor(int side);      /* ultrawide: the HUD that follows belongs to the left (-1), middle (0) or right (1) */
void fhUiTextCommand(int index);/* queued text: use the side it was queued with */
void fhUiTextDone(void);
int fhConfigFullscreen(void);
int fhConfigVsync(void);
int fhConfigFrameLimit(void);
long long fhConfigFramePeriodNs(void);
void fhConfigSetFrameLimit(int limit, long long periodNs);
f32 fhConfigRenderScale(void);
AuroraBackend fhConfigBackend(void);
int fhConfigRevision(void);
int fhConfigLanguage(void);
const char* fhConfigMemoryCardPath(void);
const char* fhConfigAutosavePath(void);
const char* fhConfigUserPath(void);
const char* fhConfigCachePath(void);

#ifdef __cplusplus
}
#endif

#endif /* FOXHOLLOW_CONFIG_H_ */

#ifdef __cplusplus
extern "C" {
#endif
void fhConfigPollLive(void);
int fhConfigAmethystChar(void);
int fhConfigAmValue(int idx);
/* AUDIO tab: separate volumes for groups of sound effects, in percent */
#define FH_SFX_USER_WORLD 0
#define FH_SFX_USER_PLAYER 1
#define FH_SFX_USER_TRICKY 2
#define FH_SFX_USER_ENEMY 3
#define FH_SFX_USER_MENU 4
#define FH_SFX_USER_COUNT 5
extern int gFhSfxUserPct[FH_SFX_USER_COUNT];
extern int gFhSfxUserGen; /* changes whenever a volume is changed */
void fhAudioSetUserVolumes(int master, int music, int voices, int effects, const int* sfxPct);
#define FH_CHEAT_INF_HEALTH 13
#define FH_CHEAT_INF_MAGIC 14
#define FH_CHEAT_MAX_SCARABS 15
#define FH_CHEAT_TRICKY_FULL 16
#define FH_CHEAT_SPEED 17
#define FH_CHEAT_MOON_JUMP 18
#define FH_OPT_FAST_TEXT 19
#define FH_OPT_SKIP_CUTSCENE 20
#define FH_MOD_DAMAGE_TAKEN 21
#define FH_MOD_ONE_HIT_KILL 22
#define FH_MOD_UNLOCK_ALL 23
#define FH_CHEAT_MAX_RESOURCES 28
#define FH_OPT_CLIMB_SPEED 29
#define FH_MOD_RESPAWN_DELAY 30
#define FH_OPT_KRYSTAL_CUTSCENE_FOX 31
#define FH_MOD_EASY_OVERHEAD 32
#define FH_CHEAT_PERFECT_FEAR 33
#define FH_CHEAT_EASY_FLAME 34
#define FH_CHEAT_ARWING_INV 35
#define FH_CHEAT_OFP_STRAIGHT 36
#define FH_CHEAT_MAX_FUEL 37
#define FH_OPT_ARWING_FOV 41 /* steps of +5 degrees */
#define FH_OPT_NO_HEAT_WAVES 40 /* 1 = no full-screen heat haze */
#define FH_ACH_COUNTER_KILLS 0
#define FH_ACH_COUNTER_DEATHS 1
#define FH_ACH_COUNTER_TRICKY_FED 2
#define FH_ACH_COUNTER_DODGES 3
#define FH_ACH_COUNTER_SPENT 4   /* scarabs spent */
#define FH_ACH_COUNTER_MINUTES 5 /* minutes played */
#define FH_ACH_COUNTER_STREAK 6  /* enemies defeated since the last death */
#define FH_ACH_COUNTER_PHOTOS 7
#define FH_ACH_COUNTER_COUNT 8
int fhAchUnlock(int id);
int fhAchIsUnlocked(int id);
void fhAchCount(int counter);
int fhAchCounter(int counter);
void fhAchPhoto(void);     /* photo mode saved a picture */
int fhAchPhotoTaken(void); /* how many since the last call */
void fhAchAdd(int counter, int n);
void fhAchReset(int counter);
int fhAchClock(void);      /* counts play time; returns the hour of the day */
unsigned long long fhAchMask(void);
int fhCheatsActive(void);
int fhConfigTakePendingScreenStyle(void); /* 1 if the aspect ratio was just changed live */
/* Gyro aiming: virtual stick offset (-1..1, +x = right, +y = same as stick up) from the phone's gyroscope.
   Call only from aim/flight controls; re-centers automatically when a new aim session starts. */
void fhGyroAim(float* outX, float* outY);
/* Cheat-earned achievements: conditions that became true while cheats were on are remembered (persisted)
   and only award after that condition has gone false and come back legitimately. */
void fhAchBlock(unsigned long long conditionMask);
void fhAchAward(unsigned long long conditionMask);
int fhConfigKrystalSwap(void);
int fhConfigFreeCamera(void);
/* Mouse look and aim (Windows version, port/src/pc/fhpc_kbm.cpp). Radians moved this frame: +x = right, +y = down. */
#ifdef _WIN32
int fhPcMouseOn(void);
void fhPcMouseLook(float* x, float* y);
void fhPcMouseAim(float* x, float* y);
int fhPcWheelPending(void);
int fhPcWheelTake(void);
unsigned fhPcPadFrame(void);
const char* fhPcPromptKey(int which);
#else
#define fhPcMouseOn() 0
#define fhPcMouseLook(x, y) ((void)(*(x) = *(y) = 0.0f))
#define fhPcMouseAim(x, y) ((void)(*(x) = *(y) = 0.0f))
#define fhPcWheelPending() 0
#define fhPcWheelTake() 0
#define fhPcPadFrame() 0u
#define fhPcPromptKey(which) ((const char*)0)
#endif
int fhConfigCMenuBtn(void);
int fhConfigFreeCamBtn(void);
int fhConfigCam360SensPct(void);
int fhCMenuReqActive(void);
void fhCMenuReqClear(void);
int fhCMenuIsOpenNow(void);
int fhConfigFovBoost(void);
void fhConfigSetEnhance(int drawDistPct, int shadowHigh);
float fhConfigDrawDistScale(void);
int fhConfigShadowHigh(void);
int fhConfigInvertCamY(void);
int fhConfigInvertCamX(void);
int fhConfigInvertStaffAimY(void);
int fhConfigInvertArwingY(void);
int fhConfigGalleryOpen(void);
int fhConfigAudioMuted(void);
int fhConfigDebugOverlay(void);
#ifdef __cplusplus
}
#endif

extern void* gFhPlayerObj;
void fhKrystalSwapUpdate(void* obj);
int fhKrystalIsActive(void* obj);
