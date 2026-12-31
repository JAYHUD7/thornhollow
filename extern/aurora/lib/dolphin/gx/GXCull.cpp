#include "gx.hpp"
#include "__gx.h"

extern "C" {

extern float g_fhUiScale;
extern float g_fhUiShift;
u32 g_fhScissor[4];  // as the game set it, before the ultrawide squeeze

void GXSetScissor(u32 left, u32 top, u32 width, u32 height) {
  g_fhScissor[0] = left;
  g_fhScissor[1] = top;
  g_fhScissor[2] = width;
  g_fhScissor[3] = height;
  if (g_fhUiScale != 1.f) {
    const float x0 = 320.f + (static_cast<float>(static_cast<s32>(left)) - 320.f) * g_fhUiScale + g_fhUiShift;
    const float x1 = 320.f + (static_cast<float>(static_cast<s32>(left + width)) - 320.f) * g_fhUiScale + g_fhUiShift;
    const s32 l = static_cast<s32>(x0);
    s32 r = static_cast<s32>(x1);
    if (static_cast<float>(r) < x1) { ++r; }
    left = static_cast<u32>(l);
    width = static_cast<u32>(r > l ? r - l : 0);
  }
  const u32 tp = top + 342;
  const u32 lf = left + 342;
  const u32 bm = tp + height - 1;
  const u32 rt = lf + width - 1;

  SET_REG_FIELD(0, __gx->suScis0, 11, 0, tp);
  SET_REG_FIELD(0, __gx->suScis0, 11, 12, lf);
  SET_REG_FIELD(0, __gx->suScis1, 11, 0, bm);
  SET_REG_FIELD(0, __gx->suScis1, 11, 12, rt);

  GX_WRITE_RAS_REG(__gx->suScis0);
  GX_WRITE_RAS_REG(__gx->suScis1);
  __gx->bpSent = 1;
}

// Switches the squeeze and sends the current viewport and scissor again with it. Returns the old value.
float aurora_fh_ui_scale(float scale) {
  const float old = g_fhUiScale;
  if (scale == old) { return old; }
  u32 l, t, w, h;
  GXGetScissor(&l, &t, &w, &h);
  g_fhUiScale = scale;
  GXSetScissor(l, t, w, h);
  GXSetViewport(__gx->vpLeft, __gx->vpTop, __gx->vpWd, __gx->vpHt, __gx->vpNearz, __gx->vpFarz);
  return old;
}

// Moves the squeezed 2D sideways (in 640ths of the screen). Has no effect while the squeeze is off.
void aurora_fh_ui_shift(float shift) {
  if (shift == g_fhUiShift) { return; }
  g_fhUiShift = shift;
  if (g_fhUiScale != 1.f) {
    GXSetScissor(g_fhScissor[0], g_fhScissor[1], g_fhScissor[2], g_fhScissor[3]);
    GXSetViewport(__gx->vpLeft, __gx->vpTop, __gx->vpWd, __gx->vpHt, __gx->vpNearz, __gx->vpFarz);
  }
}

// TODO GXSetScissorBoxOffset

void GXSetCullMode(GXCullMode mode) {
  // Swap front/back to match hardware convention
  GXCullMode hwMode;
  switch (mode) {
  case GX_CULL_FRONT:
    hwMode = GX_CULL_BACK;
    break;
  case GX_CULL_BACK:
    hwMode = GX_CULL_FRONT;
    break;
  default:
    hwMode = mode;
    break;
  }
  SET_REG_FIELD(0, __gx->genMode, 2, 14, hwMode);
  __gx->dirtyState |= 4; // gen mode dirty
}

void GXSetClipMode(GXClipMode mode) {
  GX_WRITE_XF_REG(5, mode);
  __gx->bpSent = 1;
}

void GXSetCoPlanar(GXBool enable) {
  u32 reg;
  SET_REG_FIELD(0, __gx->genMode, 1, 19, enable);

  // This sets a mask that causes only one bit to be updated in genMode on the next write.
  reg = 0x0008000;
  SET_REG_FIELD(0, reg, 8, 24, 0xFE);
  SET_REG_FIELD(0, reg, 24, 0, 1 << 19);
  GX_WRITE_RAS_REG(reg);

  // immediately flush
  GX_WRITE_RAS_REG(__gx->genMode);
}
}
