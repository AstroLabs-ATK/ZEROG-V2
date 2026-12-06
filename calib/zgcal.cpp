// ZERO-G CAL: a user plugin that corrects the analogue sticks and the motion sensors before a game reads them.
//  * sticks: subtracts the measured rest offset, adds a small deadzone and stretches the measured range back to 0..255;
//  * motion: subtracts the measured gyro bias and the accelerometer level error (angular velocity and acceleration only; the system's own
//    orientation fields are not touched).
// Hooks the exports of SceCtrl (library 0xD197E3C7) and SceMotion (module SceDriverUser, library 0xDC571B3F). Nothing here is kernel code.
// Settings come from ux0:data/zerog_cal/cal.bin (written by the ZERO-G LAB app). The file is re-read about every 5 s, so a new calibration
// takes effect without a reboot. A missing or damaged file means no correction. The LAB app itself is skipped (title ZEROGLAB1) so that
// it keeps seeing the raw values it needs for measuring. NOT run on a Vita yet: whether these exports hook in your setup is unverified.
#include <psp2/ctrl.h>
#include <psp2/motion.h>
#include <psp2/appmgr.h>
#ifndef SCE_APPMGR_APP_PARAM_TITLE_ID
#define SCE_APPMGR_APP_PARAM_TITLE_ID 12   // VitaSDK headers do not name it; VitaShell passes 12 for the title id
#endif
#include <psp2/io/fcntl.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <taihen.h>
#define ZG_PLUGIN_HEAP_BYTES (2 * 1024)
#include "../common/plugin_rt.h"
#include "zerog/calib.h"

template <class R, class... A>
static R taiNext(tai_hook_ref_t ref, A... a) {   // TAI_CONTINUE does not compile in C++
  struct _tai_hook_user *cur = (struct _tai_hook_user *)ref, *next = (struct _tai_hook_user *)cur->next;
  using F = R (*)(A...);
  return next ? ((F)next->func)(a...) : ((F)cur->old)(a...);
}

static zerog::cal::Calib g_cal;
static uint64_t g_lastLoad = 0; static bool g_titleTried = false, g_skip = false;

static void refresh() {
  const uint64_t now = sceKernelGetProcessTimeWide();
  if (g_lastLoad != 0 && now - g_lastLoad < 5000000) return;
  g_lastLoad = now;
  if (!g_titleTried) { g_titleTried = true; char t[16] = {0}; if (sceAppMgrAppParamGetString(0, SCE_APPMGR_APP_PARAM_TITLE_ID, t, sizeof t) >= 0) g_skip = t[0]=='Z' && t[1]=='E' && t[2]=='R' && t[3]=='O' && t[4]=='G' && t[5]=='L' && t[6]=='A' && t[7]=='B'; }
  static zerog::cal::Calib c; static uint8_t buf[sizeof(zerog::cal::Calib)];
  SceUID f = sceIoOpen("ux0:data/zerog_cal/cal.bin", SCE_O_RDONLY, 0);
  if (f < 0) { g_cal = zerog::cal::Calib(); return; }
  const int n = sceIoRead(f, buf, sizeof buf); sceIoClose(f);
  if (!zerog::cal::load(buf, n > 0 ? (size_t)n : 0, c)) c = zerog::cal::Calib();
  g_cal = c;
}

static void fixPads(SceCtrlData* d, int n) {
  if (g_skip || !g_cal.sticksOn || !d || n <= 0) return;
  for (int i = 0; i < n; ++i) { zerog::cal::applyStick(g_cal.left, d[i].lx, d[i].ly); zerog::cal::applyStick(g_cal.right, d[i].rx, d[i].ry); }
}

// one hook per exported function (the originals differ only in name; all take (port, buffer, count) and return the number read)
#define ZG_CTRL_HOOK(NAME, NIDV)                                                                                     \
  static tai_hook_ref_t r_##NAME; static SceUID h_##NAME = -1;                                                       \
  static int hk_##NAME(int port, SceCtrlData* d, int n) { refresh(); const int r = taiNext<int, int, SceCtrlData*, int>(r_##NAME, port, d, n); if (r > 0) fixPads(d, r); return r; } \
  static constexpr uint32_t NID_##NAME = NIDV;
ZG_CTRL_HOOK(peek1, 0xA9C3CED6)   // sceCtrlPeekBufferPositive
ZG_CTRL_HOOK(peek2, 0x15F81E8C)   // sceCtrlPeekBufferPositive2
ZG_CTRL_HOOK(peekE, 0xA59454D3)   // sceCtrlPeekBufferPositiveExt
ZG_CTRL_HOOK(peekE2, 0x860BF292)  // sceCtrlPeekBufferPositiveExt2
ZG_CTRL_HOOK(read1, 0x67E7AB83)   // sceCtrlReadBufferPositive
ZG_CTRL_HOOK(read2, 0xC4226A3E)   // sceCtrlReadBufferPositive2
ZG_CTRL_HOOK(readE, 0xE2D99296)   // sceCtrlReadBufferPositiveExt
ZG_CTRL_HOOK(readE2, 0xA7178860)  // sceCtrlReadBufferPositiveExt2
static constexpr uint32_t NID_CTRL_LIB = 0xD197E3C7;

static constexpr uint32_t NID_MOTION_LIB = 0xDC571B3F, NID_MGETSTATE = 0xBDB32767, NID_MGETSENSOR = 0x47D679EA;
static tai_hook_ref_t r_mstate, r_msensor; static SceUID h_mstate = -1, h_msensor = -1;
static int hk_mstate(SceMotionState* s) {
  refresh(); const int r = taiNext<int, SceMotionState*>(r_mstate, s);
  if (r >= 0 && s && !g_skip && g_cal.motionOn) { float g[3] = {s->angularVelocity.x, s->angularVelocity.y, s->angularVelocity.z}, a[3] = {s->acceleration.x, s->acceleration.y, s->acceleration.z};
    zerog::cal::applyMotion(g_cal, g, a); s->angularVelocity.x = g[0]; s->angularVelocity.y = g[1]; s->angularVelocity.z = g[2]; s->acceleration.x = a[0]; s->acceleration.y = a[1]; }
  return r;
}
static int hk_msensor(SceMotionSensorState* s, int n) {
  refresh(); const int r = taiNext<int, SceMotionSensorState*, int>(r_msensor, s, n);
  if (r > 0 && s && !g_skip && g_cal.motionOn) for (int i = 0; i < r && i < n; ++i) { float g[3] = {s[i].gyro.x, s[i].gyro.y, s[i].gyro.z}, a[3] = {s[i].accelerometer.x, s[i].accelerometer.y, s[i].accelerometer.z};
    zerog::cal::applyMotion(g_cal, g, a); s[i].gyro.x = g[0]; s[i].gyro.y = g[1]; s[i].gyro.z = g[2]; s[i].accelerometer.x = a[0]; s[i].accelerometer.y = a[1]; }
  return r;
}

#define ZG_HOOK_ON(NAME) h_##NAME = taiHookFunctionExport(&r_##NAME, "SceCtrl", NID_CTRL_LIB, NID_##NAME, (const void *)hk_##NAME)
#define ZG_HOOK_OFF(NAME) if (h_##NAME >= 0) taiHookRelease(h_##NAME, r_##NAME)
extern "C" int module_start(SceSize, const void *) {
  g_cal = zerog::cal::Calib(); g_lastLoad = 0; g_titleTried = false; g_skip = false;   // static constructors do not run in this plugin
  ZG_HOOK_ON(peek1); ZG_HOOK_ON(peek2); ZG_HOOK_ON(peekE); ZG_HOOK_ON(peekE2); ZG_HOOK_ON(read1); ZG_HOOK_ON(read2); ZG_HOOK_ON(readE); ZG_HOOK_ON(readE2);
  h_mstate = taiHookFunctionExport(&r_mstate, "SceDriverUser", NID_MOTION_LIB, NID_MGETSTATE, (const void *)hk_mstate);
  h_msensor = taiHookFunctionExport(&r_msensor, "SceDriverUser", NID_MOTION_LIB, NID_MGETSENSOR, (const void *)hk_msensor);
  return SCE_KERNEL_START_SUCCESS;
}
extern "C" int module_stop(SceSize, const void *) {
  ZG_HOOK_OFF(peek1); ZG_HOOK_OFF(peek2); ZG_HOOK_OFF(peekE); ZG_HOOK_OFF(peekE2); ZG_HOOK_OFF(read1); ZG_HOOK_OFF(read2); ZG_HOOK_OFF(readE); ZG_HOOK_OFF(readE2);
  if (h_mstate >= 0) taiHookRelease(h_mstate, r_mstate);
  if (h_msensor >= 0) taiHookRelease(h_msensor, r_msensor);
  return SCE_KERNEL_STOP_SUCCESS;
}
