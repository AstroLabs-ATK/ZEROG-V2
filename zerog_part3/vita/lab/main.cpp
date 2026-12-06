// ZERO-G LAB: one app for testing and calibrating the Vita: buttons and sticks, touch, motion, screen colours, a pixel finder, audio output
// tones, a microphone listener, and stick, motion and screen calibration. It replaces the separate ZERO-G TEST and ZERO-G AUDIO apps.
//
// Honest limits: dead pixels cannot be repaired by software; the pixel finder only records where they are (ux0:data/zerog_hud/pixels.txt) so the
// HUD plugin can lighten the neighbours of a dark dot. The pixel exerciser is EXPERIMENTAL and unproven on an OLED. Stick and motion corrections are
// software offsets applied by the ZERO-G CAL plugin. The audio input numbers are dBFS of the raw mic signal, not calibrated levels. Output tones
// are limited to -6 dBFS and start at -24 dBFS: TURN THE HEADPHONE VOLUME DOWN before the first tone. Nothing here has been run on a Vita yet.
//
// Controls: hold SELECT and press left/right to change page; hold SELECT + START for 1 s to quit. Every other button belongs to the page.
#include <psp2/audioin.h>
#include <psp2/audioout.h>
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/motion.h>
#include <psp2/touch.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>
#include <vita2d.h>
#include "../common/vitafs.h"
#include "zerog/analyzer.h"
#include "zerog/calib.h"
#include "zerog/devtest.h"
#include "zerog/fastscroll.h"
#include "zerog/inputinsight.h"
#include "zerog/palette.h"
#include "zerog/tonegen.h"

namespace pal = zerog::pal;
namespace dt = zerog::devtest;

static const char* kRoot = "ux0:data/zerog_hud";
static const char* kPixels = "ux0:data/zerog_hud/pixels.txt";
static vita2d_pgf* gFont = nullptr;
static uint64_t nowUs() { return sceKernelGetProcessTimeWide(); }
static void text(float x, float y, uint32_t c, float s, const char* t) { vita2d_pgf_draw_text(gFont, x, y, c, s, t); }

enum Page { kButtons, kTouch, kMotion, kColours, kPixelFinder, kExercise, kAudioOut, kAudioIn, kStickCal, kMotionCal, kScreenSetup, kPages };
static const char* kPageNames[kPages] = {"Buttons and sticks", "Touch", "Motion", "Screen colours", "Pixel finder", "Pixel exerciser", "Audio output", "Audio input", "Stick calibration", "Motion calibration", "Screen setup"};

// ---- buttons -------------------------------------------------------------------------------------------------------------------------
struct Btn { unsigned mask; const char* name; };
static const Btn kBtns[] = {{SCE_CTRL_UP, "Up"}, {SCE_CTRL_DOWN, "Down"}, {SCE_CTRL_LEFT, "Left"}, {SCE_CTRL_RIGHT, "Right"},
  {SCE_CTRL_TRIANGLE, "Triangle"}, {SCE_CTRL_CIRCLE, "Circle"}, {SCE_CTRL_CROSS, "Cross"}, {SCE_CTRL_SQUARE, "Square"},
  {SCE_CTRL_LTRIGGER, "L"}, {SCE_CTRL_RTRIGGER, "R"}, {SCE_CTRL_START, "Start"}, {SCE_CTRL_SELECT, "Select"}, {SCE_CTRL_PSBUTTON, "PS"}};
static const int kBtnN = int(sizeof kBtns / sizeof kBtns[0]);
static unsigned gSeen = 0;   // buttons that have been pressed at least once on this page

static void stickBox(float cx, float cy, int x, int y, const char* label) {
  vita2d_draw_rectangle(cx - 66, cy - 66, 132, 132, pal::panel);
  vita2d_draw_rectangle(cx - 66, cy, 132, 1, pal::dim); vita2d_draw_rectangle(cx, cy - 66, 1, 132, pal::dim);
  vita2d_draw_fill_circle(cx + (x - 128) * 66.f / 128.f, cy + (y - 128) * 66.f / 128.f, 6, pal::rubellite);
  char b[64]; snprintf(b, sizeof b, "%s  x %d  y %d", label, x, y); text(cx - 66, cy + 92, pal::text, 0.75f, b);
}

static dt::StickRest gRestL, gRestR;
static void drawButtons(const SceCtrlData& pad) {
  text(40, 70, pal::rubellite, 1.2f, "Buttons and sticks");
  for (int i = 0; i < kBtnN; ++i) {
    const int col = i % 5, row = i / 5; const float x = 40.f + col * 120.f, y = 100.f + row * 44.f;
    const bool on = (pad.buttons & kBtns[i].mask) != 0, seen = (gSeen & kBtns[i].mask) != 0;
    vita2d_draw_rectangle(x, y, 108, 34, on ? pal::emerald : (seen ? pal::panel : pal::recess));
    text(x + 8, y + 24, on ? pal::moonstone : (seen ? pal::text : pal::dim), 0.8f, kBtns[i].name);
  }
  stickBox(150, 340, pad.lx, pad.ly, "Left"); stickBox(450, 340, pad.rx, pad.ry, "Right");
  // rest test results
  const dt::StickRest* r[2] = {&gRestL, &gRestR}; const char* nm[2] = {"Left stick", "Right stick"};
  for (int i = 0; i < 2; ++i) {
    char b[160]; const float x = 640.f, y = 150.f + i * 80.f;
    if (r[i]->running) snprintf(b, sizeof b, "%s: measuring %.0f s, hands off", nm[i], dt::StickRest::kSeconds - r[i]->t);
    else if (r[i]->done()) snprintf(b, sizeof b, "%s: moved at most %d counts, rests %d off centre", nm[i], r[i]->worst(), r[i]->centreOffset());
    else snprintf(b, sizeof b, "%s: not measured", nm[i]);
    text(x, y, pal::text, 0.7f, b);
    if (r[i]->done()) text(x, y + 26, dt::driftClass(r[i]->worst()) == 0 ? pal::emerald : (dt::driftClass(r[i]->worst()) == 1 ? pal::citrine : pal::ruby), 0.7f, dt::driftText(dt::driftClass(r[i]->worst())));
  }
  text(640, 330, pal::dim, 0.7f, "Triangle: measure both sticks for 5 s.");
  text(640, 352, pal::dim, 0.7f, "Let go of the sticks first. The limits are");
  text(640, 374, pal::dim, 0.7f, "rules of thumb, not a Sony specification.");
  text(640, 410, pal::dim, 0.7f, "Dim names = never pressed on this page.");
}

// ---- touch ---------------------------------------------------------------------------------------------------------------------------
static int gMaxTouch[2] = {0, 0};
static void drawTouch() {
  text(40, 70, pal::rubellite, 1.2f, "Touch");
  const char* nm[2] = {"Front", "Back"}; const float w[2] = {1920.f, 1919.f}, h[2] = {1088.f, 890.f};
  for (int p = 0; p < 2; ++p) {
    SceTouchData td; memset(&td, 0, sizeof td); sceTouchPeek(p, &td, 1);
    const float bx = 40.f + p * 450.f, by = 110.f, bw = 420.f, bh = 340.f;
    vita2d_draw_rectangle(bx, by, bw, bh, pal::panel);
    const int n = int(td.reportNum); gMaxTouch[p] = std::max(gMaxTouch[p], n);
    for (int i = 0; i < n && i < SCE_TOUCH_MAX_REPORT; ++i)
      vita2d_draw_fill_circle(bx + td.report[i].x / w[p] * bw, by + td.report[i].y / h[p] * bh, 10, i == 0 ? pal::rubellite : pal::sapphire);
    char b[96]; snprintf(b, sizeof b, "%s panel: %d points now, most seen %d", nm[p], n, gMaxTouch[p]); text(bx, by + bh + 28, pal::text, 0.75f, b);
  }
  text(40, 520, pal::dim, 0.7f, "Drag across every corner and edge. A gap that does not register means a dead zone.");
}

// ---- motion --------------------------------------------------------------------------------------------------------------------------
static float gPeakG[3] = {0, 0, 0};
static void drawMotion(const SceCtrlData& pad) {
  SceMotionState ms; memset(&ms, 0, sizeof ms); sceMotionGetState(&ms);
  text(40, 70, pal::rubellite, 1.2f, "Motion"); char b[160];
  const float g[3] = {ms.angularVelocity.x, ms.angularVelocity.y, ms.angularVelocity.z}, a[3] = {ms.acceleration.x, ms.acceleration.y, ms.acceleration.z};
  if (pad.buttons & SCE_CTRL_TRIANGLE) gPeakG[0] = gPeakG[1] = gPeakG[2] = 0.f;
  for (int i = 0; i < 3; ++i) { gPeakG[i] = std::max(gPeakG[i], fabsf(g[i])); }
  snprintf(b, sizeof b, "Accelerometer (g):  x %+.3f   y %+.3f   z %+.3f", a[0], a[1], a[2]); text(40, 120, pal::text, 0.85f, b);
  const float mag = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); float pitch, roll; zerog::cal::tilt(a, pitch, roll);
  snprintf(b, sizeof b, "Total pull %.3f g (about 1.000 at rest)     tilt: pitch %+.1f deg   roll %+.1f deg", mag, pitch, roll); text(40, 150, pal::text, 0.78f, b);
  snprintf(b, sizeof b, "Gyro (rad/s):  x %+.3f   y %+.3f   z %+.3f", g[0], g[1], g[2]); text(40, 196, pal::text, 0.85f, b);
  static const char* ax[3] = {"x", "y", "z"};
  for (int i = 0; i < 3; ++i) { const float y = 224.f + i * 26.f; vita2d_draw_rectangle(80, y, 400, 14, pal::recess); vita2d_draw_rectangle(280, y - 2, 1, 18, pal::dim);
    const float w = std::max(-1.f, std::min(1.f, g[i] / 3.f)) * 200.f; vita2d_draw_rectangle(w >= 0 ? 280.f : 280.f + w, y, fabsf(w), 14, pal::emerald);
    const float pk = std::min(1.f, gPeakG[i] / 3.f) * 200.f; vita2d_draw_rectangle(280.f + pk, y, 2, 14, pal::citrine); vita2d_draw_rectangle(280.f - pk, y, 2, 14, pal::citrine); text(50, y + 13, pal::dim, 0.7f, ax[i]); }
  text(40, 340, pal::dim, 0.75f, "The gyro measures how fast you rotate, so it reads zero whenever the Vita is still, flat or not. Turn it and the bars move.");
  text(40, 366, pal::dim, 0.75f, "The accelerometer shows tilt: flat on a table, z is about 1 g and x, y near 0. Yellow marks are the peaks (Triangle clears them).");
  text(40, 392, pal::dim, 0.75f, "If the gyro creeps while still, or x/y are not 0 when flat, use the Motion calibration page.");
}

// ---- screen colours ------------------------------------------------------------------------------------------------------------------
static const int kColourN = 12; static int gColour = 0; static float gHint = 3.f;
static const char* kColourNames[kColourN] = {"Black", "White", "Red", "Green", "Blue", "Grey 50%", "Grey ramp", "Colour ramp", "Grid", "Checker", "Cyan", "Magenta"};
static void drawColours() {
  static const uint32_t solid[kColourN] = {pal::rgb(0, 0, 0), pal::rgb(255, 255, 255), pal::rgb(255, 0, 0), pal::rgb(0, 255, 0), pal::rgb(0, 0, 255), pal::rgb(128, 128, 128), 0, 0, 0, 0, pal::rgb(0, 255, 255), pal::rgb(255, 0, 255)};
  const int c = gColour;
  if (c == 6) { for (int i = 0; i < 32; ++i) { const int v = i * 255 / 31; vita2d_draw_rectangle(i * 30.f, 0, 30, 544, pal::rgb(uint8_t(v), uint8_t(v), uint8_t(v))); } }
  else if (c == 7) { for (int i = 0; i < 32; ++i) { const int v = i * 255 / 31;
      vita2d_draw_rectangle(i * 30.f, 0, 30, 181, pal::rgb(uint8_t(v), 0, 0)); vita2d_draw_rectangle(i * 30.f, 181, 30, 182, pal::rgb(0, uint8_t(v), 0)); vita2d_draw_rectangle(i * 30.f, 363, 30, 181, pal::rgb(0, 0, uint8_t(v))); } }
  else if (c == 8) { vita2d_draw_rectangle(0, 0, 960, 544, pal::rgb(0, 0, 0)); for (int x = 0; x < 960; x += 40) vita2d_draw_rectangle(float(x), 0, 1, 544, pal::rgb(200, 200, 200)); for (int y = 0; y < 544; y += 40) vita2d_draw_rectangle(0, float(y), 960, 1, pal::rgb(200, 200, 200)); }
  else if (c == 9) { for (int y = 0; y < 544; y += 34) for (int x = 0; x < 960; x += 60) vita2d_draw_rectangle(float(x), float(y), 60, 34, ((x / 60 + y / 34) & 1) ? pal::rgb(255, 255, 255) : pal::rgb(0, 0, 0)); }
  else vita2d_draw_rectangle(0, 0, 960, 544, solid[c]);
  if (gHint > 0.f) { vita2d_draw_rectangle(0, 500, 960, 44, pal::withAlpha(pal::rgb(0, 0, 0), 0.7f)); char b[96]; snprintf(b, sizeof b, "%s   Cross next   Circle previous", kColourNames[c]); text(20, 530, pal::moonstone, 0.8f, b); }
}

// ---- pixel finder --------------------------------------------------------------------------------------------------------------------
static std::vector<dt::Mark> gMarks; static int gCx = 480, gCy = 272; static int gBg = 0; static std::string gNote;
static const uint32_t kBgCols[5] = {pal::rgb(255, 255, 255), pal::rgb(0, 0, 0), pal::rgb(255, 0, 0), pal::rgb(0, 255, 0), pal::rgb(0, 0, 255)};
static void saveMarks() { zgfs::mkdirs(kRoot); gNote = zgfs::writeText(kPixels, dt::serialize(gMarks)) ? "saved" : "COULD NOT SAVE pixels.txt"; }
static void drawFinder() {
  const uint32_t bg = kBgCols[gBg]; vita2d_draw_rectangle(0, 0, 960, 544, bg);
  const uint32_t ink = (gBg == 0 || gBg == 3) ? pal::rgb(0, 0, 0) : pal::rgb(255, 255, 255);   // crosshair colour that stays visible on this background
  for (const dt::Mark& m : gMarks) { const uint32_t c = m.kind == 'D' ? pal::rgb(255, 0, 255) : pal::rgb(0, 200, 200); vita2d_draw_rectangle(m.x - 6.f, m.y - 6.f, 13, 1, c); vita2d_draw_rectangle(m.x - 6.f, m.y + 6.f, 13, 1, c); vita2d_draw_rectangle(m.x - 6.f, m.y - 6.f, 1, 13, c); vita2d_draw_rectangle(m.x + 6.f, m.y - 6.f, 1, 13, c); }
  // four ticks with a gap in the middle, so the pixel under the cursor stays visible
  const float x = float(gCx), y = float(gCy);
  vita2d_draw_rectangle(x - 20, y, 14, 1, ink); vita2d_draw_rectangle(x + 7, y, 14, 1, ink); vita2d_draw_rectangle(x, y - 20, 1, 14, ink); vita2d_draw_rectangle(x, y + 7, 1, 14, ink);
  const bool top = gCy > 272; const float ty = top ? 20.f : 500.f; char b[160];
  vita2d_draw_rectangle(10, ty - 16, 940, 44, pal::withAlpha(pal::rgb(0, 0, 0), 0.75f));
  snprintf(b, sizeof b, "x %d  y %d   marked %d   %s", gCx, gCy, int(gMarks.size()), gNote.c_str()); text(20, ty + 6, pal::moonstone, 0.75f, b);
  text(20, ty + 24, pal::dim, 0.6f, "d-pad move 1 px (R held 10)   Cross dark dot   Square stuck bright   Triangle remove near   L background");
}

// ---- exerciser -----------------------------------------------------------------------------------------------------------------------
static bool gExRun = false; static float gExT = 0.f, gExHold = 0.f; static const float kExMax = 180.f;
static void drawExercise() {
  if (!gExRun) {
    vita2d_draw_rectangle(0, 0, 960, 544, pal::graphite);
    text(40, 70, pal::rubellite, 1.2f, "Pixel exerciser (EXPERIMENTAL)");
    text(40, 130, pal::citrine, 0.85f, "Read this first");
    const char* l[] = {"This flashes solid colours over the whole screen for up to 3 minutes, at 2 changes a second.",
      "Some people say it can free a stuck pixel on LCD panels. Your Vita has an OLED, and there is no proof it helps.",
      "It will not fix a dead pixel. Flashing colours can trigger people who are sensitive to flashing lights.",
      "Circle stops it at any moment. If you are not sure, do not run it."};
    for (int i = 0; i < 4; ++i) text(40, 170.f + i * 30.f, pal::text, 0.75f, l[i]);
    vita2d_draw_rectangle(40, 330, 400, 10, pal::recess); vita2d_draw_rectangle(40, 330, 400.f * std::min(1.f, gExHold / 2.f), 10, pal::rubellite);
    text(40, 370, pal::dim, 0.8f, "Hold Cross for 2 seconds to start.");
    return;
  }
  static const uint32_t c[6] = {pal::rgb(255, 0, 0), pal::rgb(0, 255, 0), pal::rgb(0, 0, 255), pal::rgb(255, 255, 255), pal::rgb(0, 0, 0), pal::rgb(255, 255, 0)};
  vita2d_draw_rectangle(0, 0, 960, 544, c[int(gExT / 0.5f) % 6]);
  char b[64]; snprintf(b, sizeof b, "%.0f s of %.0f   Circle stops", gExT, kExMax); vita2d_draw_rectangle(0, 510, 300, 30, pal::withAlpha(pal::rgb(0, 0, 0), 0.7f)); text(8, 532, pal::moonstone, 0.7f, b);
}

// ---- output thread -------------------------------------------------------------------------------------------------------------------
static zerog::tone::Gen gGen;
static volatile int gOutRun = 0, gOutErr = 0; static SceUID gOutThread = -1;
static int outThread(SceSize, void*) {
  const int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, 256, 48000, SCE_AUDIO_OUT_MODE_STEREO);
  if (port < 0) { gOutErr = port; gOutRun = 0; return 0; }
  int vol[2] = {SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB}; sceAudioOutSetVolume(port, (SceAudioOutChannelFlag)(SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH), vol);
  static int16_t buf[256 * 2];
  while (gOutRun) { gGen.fill(buf, 256); sceAudioOutOutput(port, buf); }
  gGen.setMode(zerog::tone::kOff); for (int i = 0; i < 8; ++i) { gGen.fill(buf, 256); sceAudioOutOutput(port, buf); }   // let the fade finish
  sceAudioOutReleasePort(port); return 0;
}
static void outStart() { if (gOutRun) return; gOutErr = 0; gOutRun = 1; gOutThread = sceKernelCreateThread("zg_audio_out", outThread, 0x10000100, 0x10000, 0, 0, NULL); if (gOutThread >= 0) sceKernelStartThread(gOutThread, 0, NULL); else { gOutRun = 0; gOutErr = gOutThread; } }
static void outStop() { if (!gOutRun && gOutThread < 0) return; gOutRun = 0; if (gOutThread >= 0) { sceKernelWaitThreadEnd(gOutThread, NULL, NULL); sceKernelDeleteThread(gOutThread); gOutThread = -1; } }

// ---- input thread --------------------------------------------------------------------------------------------------------------------
static zerog::insight::Meter gMeter; static zerog::analyze::Analyzer gAna;
static zerog::insight::Stats gStats; static zerog::analyze::Readout gRead;   // copies for the screen; a torn read only shows a number that is a frame old
static volatile int gInRun = 0, gInErr = 0, gInReset = 0; static SceUID gInThread = -1;
static int inThread(SceSize, void*) {
  const int port = sceAudioInOpenPort(SCE_AUDIO_IN_PORT_TYPE_RAW, 768, 48000, SCE_AUDIO_IN_PARAM_FORMAT_S16_MONO);
  if (port < 0) { gInErr = port; gInRun = 0; return 0; }
  gMeter.init(48000.f); gAna.init(48000.f);
  static int16_t buf[768]; static float st[768 * 2];
  while (gInRun) {
    if (gInReset) { gMeter.reset(); gInReset = 0; }
    const int r = sceAudioInInput(port, buf); if (r < 0) { gInErr = r; break; }
    gMeter.feed(buf, 768);
    for (int i = 0; i < 768; ++i) { st[2 * i] = st[2 * i + 1] = float(buf[i]) / 32768.f; }
    gAna.push(st, 768); gAna.update(768.f / 48000.f);
    gStats = gMeter.stats(); gRead = gAna.read();
  }
  sceAudioInReleasePort(port); gInRun = 0; return 0;
}
static void inStart() { if (gInRun) return; gInErr = 0; gInRun = 1; gInThread = sceKernelCreateThread("zg_audio_in", inThread, 0x10000100, 0x10000, 0, 0, NULL); if (gInThread >= 0) sceKernelStartThread(gInThread, 0, NULL); else { gInRun = 0; gInErr = gInThread; } }
static void inStop() { gInRun = 0; if (gInThread >= 0) { sceKernelWaitThreadEnd(gInThread, NULL, NULL); sceKernelDeleteThread(gInThread); gInThread = -1; } }

// ---- drawing -------------------------------------------------------------------------------------------------------------------------
static void bar(float x, float y, float w, float h, float frac, uint32_t col) { vita2d_draw_rectangle(x, y, w, h, pal::recess); vita2d_draw_rectangle(x, y, w * std::max(0.f, std::min(1.f, frac)), h, col); }
static float dbFrac(float db) { return (db + 60.f) / 60.f; }

static void drawAudioOut(int sel, bool playing) {
  text(40, 70, pal::rubellite, 1.2f, "Output check");
  text(40, 104, pal::citrine, 0.75f, "Turn the headphone volume down before the first tone. Start quiet, raise slowly.");
  for (int i = 1; i < zerog::tone::kModes; ++i) {
    const float y = 140.f + (i - 1) * 36.f; if (i == sel) vita2d_draw_rectangle(36, y - 24, 700, 32, pal::panel);
    const bool on = playing && gGen.mode() == i; text(50, y, on ? pal::emerald : (i == sel ? pal::text : pal::dim), 0.9f, zerog::tone::modeName(i)); if (on) text(680, y, pal::emerald, 0.8f, "PLAYING");
  }
  char b[96]; snprintf(b, sizeof b, "Level %.0f dBFS   (left/right 3 dB steps, never above %.0f)", gGen.db(), zerog::tone::kMaxDb); text(40, 420, pal::text, 0.85f, b);
  bar(40, 434, 500, 14, dbFrac(gGen.db()), pal::rubellite);
  if (gOutErr) { snprintf(b, sizeof b, "Could not open the audio output: error 0x%08X", (unsigned)gOutErr); text(40, 478, pal::ruby, 0.8f, b); }
  else if (playing && gGen.mode() == zerog::tone::kSweep) { snprintf(b, sizeof b, "Sweep at %.0f Hz", gGen.sweepHz()); text(40, 478, pal::dim, 0.8f, b); }
  else text(40, 478, pal::dim, 0.7f, "Left only / right only: check each side. Polarity pair: in phase sounds centred, out of phase sounds diffuse.");
}

static void drawAudioIn() {
  text(40, 70, pal::rubellite, 1.2f, "Input listener");
  const bool run = gInRun != 0; const zerog::insight::Stats s = gStats; const zerog::analyze::Readout rd = gRead; char b[128];
  text(40, 104, run ? pal::emerald : pal::dim, 0.85f, run ? "LISTENING (mic or headset mic)" : "Stopped. Press Cross to start listening.");
  if (gInErr) { snprintf(b, sizeof b, "Input problem: error 0x%08X (mic permission or a busy mic)", (unsigned)gInErr); text(40, 130, pal::ruby, 0.8f, b); }
  if (run) {
    snprintf(b, sizeof b, "Peak %.1f dBFS", s.peakDb); text(40, 150, pal::text, 0.8f, b); bar(40, 158, 280, 12, dbFrac(s.peakDb), s.clips ? pal::ruby : pal::emerald);
    snprintf(b, sizeof b, "RMS %.1f dBFS", s.rmsDb); text(40, 196, pal::text, 0.8f, b); bar(40, 204, 280, 12, dbFrac(s.rmsDb), pal::sapphire);
    const auto ls = zerog::insight::lines(s); float y = 250.f;
    for (size_t i = 0; i < ls.size() && i < 7; ++i) { text(40, y, pal::text, 0.7f, ls[i].c_str()); y += 28.f; }
    // 32-band spectrum on the right
    for (int i = 0; i < zerog::analyze::kBands; ++i) { const float h = 150.f * rd.bands[i]; vita2d_draw_rectangle(400.f + i * 16.f, 340.f - h, 13, std::max(1.f, h), pal::amethyst); }
    text(400, 362, pal::dim, 0.6f, "40 Hz");  text(870, 362, pal::dim, 0.6f, "16 kHz");
  } else {
    text(40, 160, pal::dim, 0.75f, "Try: hold a note near the mic for a pitch reading; stay quiet for a few seconds for the noise floor;");
    text(40, 186, pal::dim, 0.75f, "clap or play loud to see clipping. A 50 or 60 Hz hum points to a charger or cable.");
  }
}

#include "calpages.h"

int main(int, char**) {
  zgfs::mkdirs(kRoot); gGen.init(48000.f);
  vita2d_init(); vita2d_set_clear_color(pal::graphite); gFont = vita2d_load_default_pgf();
  sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG); sceCtrlSetSamplingModeExt(SCE_CTRL_MODE_ANALOG_WIDE);
  sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START); sceTouchSetSamplingState(SCE_TOUCH_PORT_BACK, SCE_TOUCH_SAMPLING_STATE_START);
  sceMotionStartSampling(); calLoad(); gScrHint = 6.f; zerog::FastScroll scr; int tsel = 1;
  { std::string s; if (zgfs::readAll(kPixels, s, 64 * 1024)) gMarks = dt::parse(s); gNote = gMarks.empty() ? "no pixels marked yet" : "loaded the saved list"; }
  int page = kButtons; unsigned prev = 0; float quitHold = 0.f; uint64_t last = nowUs(); bool quit = false;
  while (!quit) {
    const uint64_t t = nowUs(); const float dt_ = std::min(0.1f, float(t - last) / 1e6f); last = t;
    SceCtrlData pad; memset(&pad, 0, sizeof pad); sceCtrlPeekBufferPositive(0, &pad, 1); const unsigned down = pad.buttons & ~prev; prev = pad.buttons;
    const bool sel = (pad.buttons & SCE_CTRL_SELECT) != 0;
    // page switch and quit use SELECT, so every other button stays free for testing
    if (sel && (down & SCE_CTRL_RIGHT)) { page = (page + 1) % kPages; gSeen = 0; gHint = 3.f; gExRun = false; gExHold = 0.f; }
    else if (sel && (down & SCE_CTRL_LEFT)) { page = (page + kPages - 1) % kPages; gSeen = 0; gHint = 3.f; gExRun = false; gExHold = 0.f; }
    if (sel && (pad.buttons & SCE_CTRL_START)) { quitHold += dt_; if (quitHold >= 1.f) quit = true; } else quitHold = 0.f;
    const bool nav = sel && (down & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT));
    gSeen |= pad.buttons;
    if (!sel && !nav) {
      if (page == kButtons) {
        if (down & SCE_CTRL_TRIANGLE) { gRestL.start(); gRestR.start(); }
        gRestL.feed(pad.lx, pad.ly, dt_); gRestR.feed(pad.rx, pad.ry, dt_);
      } else if (page == kColours) {
        gHint = std::max(0.f, gHint - dt_);
        if (down & SCE_CTRL_CROSS) { gColour = (gColour + 1) % kColourN; gHint = 2.f; }
        if (down & SCE_CTRL_CIRCLE) { gColour = (gColour + kColourN - 1) % kColourN; gHint = 2.f; }
      } else if (page == kPixelFinder) {
        const int step = (pad.buttons & SCE_CTRL_RTRIGGER) ? 10 : 1; int dx = 0, dy = 0;
        dx = (down & SCE_CTRL_LEFT) ? -step : ((down & SCE_CTRL_RIGHT) ? step : 0);
        dy = (down & SCE_CTRL_UP) ? -step : ((down & SCE_CTRL_DOWN) ? step : 0);
        if (dx || dy) dt::moveCursor(gCx, gCy, dx, dy);
        if (down & SCE_CTRL_LTRIGGER) gBg = (gBg + 1) % 5;
        if (down & SCE_CTRL_CROSS) { gNote = dt::addMark(gMarks, 'D', gCx, gCy) ? "" : "list full or off screen"; if (gNote.empty()) saveMarks(); }
        if (down & SCE_CTRL_SQUARE) { gNote = dt::addMark(gMarks, 'B', gCx, gCy) ? "" : "list full or off screen"; if (gNote.empty()) saveMarks(); }
        if (down & SCE_CTRL_TRIANGLE) { const int n = dt::removeNear(gMarks, gCx, gCy, 6); if (n) { saveMarks(); } else gNote = "nothing to remove here"; }
      } else if (page == kAudioOut) {
        const int m = scr.step(pad.buttons & SCE_CTRL_DOWN, pad.buttons & SCE_CTRL_UP, down & SCE_CTRL_DOWN, down & SCE_CTRL_UP, dt_);
        tsel = std::max(1, std::min(zerog::tone::kModes - 1, tsel + m));
        if (down & SCE_CTRL_RIGHT) gGen.setDb(gGen.db() + 3.f);
        if (down & SCE_CTRL_LEFT) gGen.setDb(gGen.db() - 3.f);
        if (down & SCE_CTRL_CROSS) { if (gOutRun && gGen.mode() == tsel) { gGen.setMode(zerog::tone::kOff); outStop(); } else { gGen.setMode(tsel); outStart(); } }
      } else if (page == kAudioIn) {
        if (down & SCE_CTRL_CROSS) { if (gInRun) inStop(); else inStart(); }
        if (down & SCE_CTRL_TRIANGLE) gInReset = 1;
      } else if (page == kStickCal) { stickUpdate(pad, down, dt_);
      } else if (page == kMotionCal) { motionUpdate(down, dt_);
      } else if (page == kScreenSetup) { screenUpdate(down, dt_);
      } else if (page == kExercise) {
        if (!gExRun) { if (pad.buttons & SCE_CTRL_CROSS) { gExHold += dt_; if (gExHold >= 2.f) { gExRun = true; gExT = 0.f; } } else gExHold = 0.f; }
        else { gExT += dt_; if ((down & SCE_CTRL_CIRCLE) || gExT >= kExMax) { gExRun = false; gExHold = 0.f; } }
      }
    }
    if (page != kAudioOut && gOutRun) { gGen.setMode(zerog::tone::kOff); outStop(); }   // sound stops when you leave its page
    if (page != kAudioIn && gInRun) inStop();
    vita2d_start_drawing(); vita2d_clear_screen();
    switch (page) {
      case kButtons: drawButtons(pad); break; case kTouch: drawTouch(); break; case kMotion: drawMotion(pad); break;
      case kColours: drawColours(); break; case kPixelFinder: drawFinder(); break; case kExercise: drawExercise(); break;
      case kAudioOut: drawAudioOut(tsel, gOutRun != 0); break; case kAudioIn: drawAudioIn(); break;
      case kStickCal: drawStickCal(pad); break; case kMotionCal: drawMotionCal(); break; default: drawScreenSetup(); break;
    }
    const bool full = (page == kColours && gHint <= 0.f) || page == kPixelFinder || (page == kExercise && gExRun) || (page == kScreenSetup);
    if (!full) { char b[128]; snprintf(b, sizeof b, "Page %d of %d: %s    hold SELECT + left/right to change page, SELECT + START 1 s to quit", page + 1, int(kPages), kPageNames[page]); text(16, 534, pal::dim, 0.65f, b); }
    if (page == kAudioOut) text(16, 516, pal::dim, 0.65f, "up/down tone   left/right level (3 dB)   Cross play/stop"); else if (page == kAudioIn) text(16, 516, pal::dim, 0.65f, "Cross start/stop listening   Triangle restart the measurements");
    if (quitHold > 0.f) vita2d_draw_rectangle(0, 538, 960.f * quitHold, 6, pal::rubellite);
    vita2d_end_drawing(); vita2d_swap_buffers();
  }
  gGen.setMode(zerog::tone::kOff); outStop(); inStop();
  if (gContrast) sceAVConfigSetDisplayColorSpaceMode(SCE_AVCONFIG_COLOR_SPACE_MODE_DEFAULT);
  sceMotionStopSampling(); vita2d_free_pgf(gFont); vita2d_fini(); sceKernelExitProcess(0); return 0;
}
