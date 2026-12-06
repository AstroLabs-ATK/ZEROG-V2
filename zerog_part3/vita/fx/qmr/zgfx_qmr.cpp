// ZERO-G FX quick-menu widgets + settings restore (user plugin).
//  * Built with ZGFX_NO_QMR (zgfx_boot.suprx): only restores the saved settings into the kernel mailbox at start.
//  * Built with QuickMenuReborn (zgfx_qmr.suprx): the same, plus a block of widgets in the Quick Menu.
// Layout values, the slider range (assumed 0..1) and the app-launch call are NOT tested on a Vita.
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/clib.h>
#include <string.h>
#define ZG_PLUGIN_HEAP_BYTES (4 * 1024)
#include "../../common/plugin_rt.h"
#include "zerog/fxchain.h"
#include "../shared/zgfx_api.h"
#include "../shared/zgfx_store.h"
#ifndef ZGFX_NO_QMR
#include <psp2/appmgr.h>
#include <quickmenureborn/qm_reborn.h>
#endif

namespace fx = zerog::fx;
static fx::Params g_p;

static void push() { g_p.seq++; ZeroGFxSetParams(&g_p, sizeof g_p); }

#ifndef ZGFX_NO_QMR
#define ID_SEP "zgfx_sep"
#define ID_TITLE "zgfx_title"
#define ID_ON_PLANE "zgfx_on_plane"
#define ID_ON_CHECK "zgfx_on_check"
#define ID_ON_TEXT "zgfx_on_text"
#define ID_PRESET "zgfx_preset"
#define ID_APP "zgfx_app"
struct Sl { const char* id; const char* label; };
static const Sl kSl[5] = {{"zgfx_s_bass", "Bass"}, {"zgfx_s_treble", "Treble"}, {"zgfx_s_vintage", "Vintage"}, {"zgfx_s_comp", "Compressor"}, {"zgfx_s_width", "Width"}};

static void presetLabel() {
  char t[48]; sceClibSnprintf(t, sizeof t, "Preset: %s  (tap to change)", fx::presetName(g_p.preset));
  QuickMenuRebornSetWidgetLabel(ID_PRESET, t);
}
static void applySliders() {
  const float bass = QuickMenuRebornGetSlidebarValue(kSl[0].id), treble = QuickMenuRebornGetSlidebarValue(kSl[1].id);
  const float vint = QuickMenuRebornGetSlidebarValue(kSl[2].id), comp = QuickMenuRebornGetSlidebarValue(kSl[3].id), wid = QuickMenuRebornGetSlidebarValue(kSl[4].id);
  g_p.eq[0].gainDb = (bass - 0.5f) * 24.f;      // low shelf +-12 dB
  g_p.eq[4].gainDb = (treble - 0.5f) * 24.f;    // high shelf +-12 dB
  for (int m : {1, 2, 3}) { g_p.modAmt[m] = vint; g_p.modOn[m] = vint > 0.02f; }   // tube, iron, tape together
  g_p.modAmt[4] = comp; g_p.modOn[4] = comp > 0.02f;
  g_p.width = wid * 2.f;
  fx::sanitize(g_p);
}
BUTTON_HANDLER(onEnable) { g_p.enabled = QuickMenuRebornGetCheckboxValue(ID_ON_CHECK) > 0; push(); zgfx::saveParams(g_p); }
BUTTON_HANDLER(onSlider) { applySliders(); push(); zgfx::saveParams(g_p); }
BUTTON_HANDLER(onPreset) { fx::applyPreset(g_p, (g_p.preset + 1) % fx::kPresets); presetLabel(); push(); zgfx::saveParams(g_p); }
BUTTON_HANDLER(onApp) { sceAppMgrLaunchAppByUri(0xFFFFF, "psgm:play?titleid=ZEROGFX01"); }
#endif

extern "C" int module_start(SceSize, const void*) {
  g_p = fx::defaults();
  zgfx::loadParams(g_p);
  if (ZeroGFxGetVersion() != ZGFX_API_VERSION) return SCE_KERNEL_START_SUCCESS;   // kernel plugin missing or other version: do nothing
#ifndef ZGFX_NO_QMR
  QuickMenuRebornSeparator(ID_SEP, SCE_SEPARATOR_HEIGHT);
  QuickMenuRebornRegisterWidget(ID_TITLE, NULL, text);
  QuickMenuRebornSetWidgetSize(ID_TITLE, SCE_PLANE_WIDTH, 50, 0, 0);
  QuickMenuRebornSetWidgetColor(ID_TITLE, 1, 1, 1, 1);
  QuickMenuRebornSetWidgetLabel(ID_TITLE, "ZERO-G FX");

  QuickMenuRebornRegisterWidget(ID_ON_PLANE, NULL, plane);
  QuickMenuRebornSetWidgetSize(ID_ON_PLANE, SCE_PLANE_WIDTH, 100, 0, 0);
  QuickMenuRebornSetWidgetColor(ID_ON_PLANE, 1, 1, 1, 0);
  QuickMenuRebornRegisterWidget(ID_ON_CHECK, ID_ON_PLANE, check_box);
  QuickMenuRebornSetWidgetSize(ID_ON_CHECK, 48, 48, 0, 0);
  QuickMenuRebornSetWidgetColor(ID_ON_CHECK, 1, 1, 1, 1);
  QuickMenuRebornSetWidgetPosition(ID_ON_CHECK, 350, 0, 0, 0);
  QuickMenuRebornAssignDefaultCheckBoxRecall(ID_ON_CHECK);
  QuickMenuRebornAssignDefaultCheckBoxSave(ID_ON_CHECK);
  QuickMenuRebornRegisterEventHanlder(ID_ON_CHECK, QMR_BUTTON_RELEASE_ID, onEnable, NULL);
  QuickMenuRebornRegisterWidget(ID_ON_TEXT, ID_ON_PLANE, text);
  QuickMenuRebornSetWidgetColor(ID_ON_TEXT, 1, 1, 1, 1);
  QuickMenuRebornSetWidgetSize(ID_ON_TEXT, 500, 75, 0, 0);
  QuickMenuRebornSetWidgetPosition(ID_ON_TEXT, -255, 0, 0, 0);
  QuickMenuRebornSetWidgetLabel(ID_ON_TEXT, "Effects on");

  QuickMenuRebornRegisterWidget(ID_PRESET, NULL, button);
  QuickMenuRebornSetWidgetSize(ID_PRESET, 500, 75, 0, 0);
  QuickMenuRebornSetWidgetColor(ID_PRESET, 1, 1, 1, 1);
  QuickMenuRebornRegisterEventHanlder(ID_PRESET, QMR_BUTTON_RELEASE_ID, onPreset, NULL);

  for (int i = 0; i < 5; ++i) {
    char tid[40], pid[40]; sceClibSnprintf(tid, sizeof tid, "%s_t", kSl[i].id); sceClibSnprintf(pid, sizeof pid, "%s_p", kSl[i].id);
    QuickMenuRebornRegisterWidget(pid, NULL, plane);
    QuickMenuRebornSetWidgetSize(pid, SCE_PLANE_WIDTH, 80, 0, 0);
    QuickMenuRebornSetWidgetColor(pid, 1, 1, 1, 0);
    QuickMenuRebornRegisterWidget(tid, pid, text);
    QuickMenuRebornSetWidgetColor(tid, 1, 1, 1, 1);
    QuickMenuRebornSetWidgetSize(tid, 300, 60, 0, 0);
    QuickMenuRebornSetWidgetPosition(tid, -250, 0, 0, 0);
    QuickMenuRebornSetWidgetLabel(tid, kSl[i].label);
    QuickMenuRebornRegisterWidget(kSl[i].id, pid, slidebar);
    QuickMenuRebornSetWidgetSize(kSl[i].id, 420, 60, 0, 0);
    QuickMenuRebornSetWidgetColor(kSl[i].id, 1, 1, 1, 1);
    QuickMenuRebornSetWidgetPosition(kSl[i].id, 150, 0, 0, 0);
    QuickMenuRebornAssignDefaultSliderRecall(kSl[i].id);
    QuickMenuRebornAssignDefaultSliderSave(kSl[i].id);
    QuickMenuRebornRegisterEventHanlder(kSl[i].id, QMR_SLIDEBAR_RELEASE_ID, onSlider, NULL);
  }
  QuickMenuRebornRegisterWidget(ID_APP, NULL, button);
  QuickMenuRebornSetWidgetSize(ID_APP, 500, 75, 0, 0);
  QuickMenuRebornSetWidgetColor(ID_APP, 1, 1, 1, 1);
  QuickMenuRebornSetWidgetLabel(ID_APP, "Open ZERO-G FX");
  QuickMenuRebornRegisterEventHanlder(ID_APP, QMR_BUTTON_RELEASE_ID, onApp, NULL);
  presetLabel();
  // Widgets that were moved earlier keep their positions (QuickMenuReborn saves them); those values win over the file for what they control.
  if (QuickMenuRebornGetCheckboxValue(ID_ON_CHECK) != QMR_CONFIG_MGR_ERROR_NOT_EXIST) g_p.enabled = QuickMenuRebornGetCheckboxValue(ID_ON_CHECK) > 0;
#endif
  push();
  return SCE_KERNEL_START_SUCCESS;
}

extern "C" int module_stop(SceSize, const void*) {
#ifndef ZGFX_NO_QMR
  QuickMenuRebornUnregisterWidget(ID_TITLE); QuickMenuRebornUnregisterWidget(ID_ON_CHECK); QuickMenuRebornUnregisterWidget(ID_ON_TEXT);
  QuickMenuRebornUnregisterWidget(ID_ON_PLANE); QuickMenuRebornUnregisterWidget(ID_PRESET); QuickMenuRebornUnregisterWidget(ID_APP);
  for (int i = 0; i < 5; ++i) { char b[40]; sceClibSnprintf(b, sizeof b, "%s_t", kSl[i].id); QuickMenuRebornUnregisterWidget(b); sceClibSnprintf(b, sizeof b, "%s_p", kSl[i].id); QuickMenuRebornUnregisterWidget(b); QuickMenuRebornUnregisterWidget(kSl[i].id); }
  QuickMenuRebornRemoveSeparator(ID_SEP);
#endif
  return SCE_KERNEL_STOP_SUCCESS;
}
