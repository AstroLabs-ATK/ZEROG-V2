// ZERO-G LAB calibration pages: sticks, motion sensors and screen setup. Included by main.cpp (uses text(), pal::, zgfs::, stickBox()).
// Honest limits: the corrections are software offsets applied by the ZERO-G CAL plugin (zgcal.suprx), not hardware repairs. Nothing here
// has been run on a Vita yet. The colour page can only switch what the system offers (the colour-space mode) and show test patterns:
// the Vita has no gamma or white-point control, and without a colour meter it cannot be measured, only judged by eye.
#pragma once
#include <psp2/avconfig.h>
#include "zerog/calib.h"

namespace cal = zerog::cal;
static const char* kCalDir = "ux0:data/zerog_cal";
static const char* kCalFile = "ux0:data/zerog_cal/cal.bin";
static cal::Calib gCal; static std::string gCalNote;

static void calLoad() { std::string s; if (zgfs::readAll(kCalFile, s, 256) && cal::load(s.data(), s.size(), gCal)) gCalNote = "loaded the saved calibration"; else { gCal = cal::Calib(); gCalNote = "no saved calibration yet"; } }
static void calSave() { cal::seal(gCal); zgfs::mkdirs(kCalDir); gCalNote = zgfs::writeAll(kCalFile, &gCal, sizeof gCal) ? "saved (the CAL plugin picks it up within about 5 s)" : "COULD NOT SAVE cal.bin"; }

// ---- sticks --------------------------------------------------------------------------------------------------------------------------
enum StickStage { sIdle, sRest, sSweepWait, sSweep, sReview };
static int gSS = sIdle; static cal::RestStat gRL, gRR; static cal::ExtentStat gEL, gER; static float gSweepT = 0.f; static cal::Stick gNewL, gNewR; static bool gNewOk = false;
static const float kSweepSeconds = 8.f;
static void stickFinish(bool useExt) {
  gNewL = cal::makeStick(gRL, gEL, useExt); gNewR = cal::makeStick(gRR, gER, useExt); gNewOk = cal::sane(gNewL) && cal::sane(gNewR); gSS = sReview;
}
static void stickUpdate(const SceCtrlData& pad, unsigned down, float dt) {
  switch (gSS) {
    case sIdle:
      if (down & SCE_CTRL_CROSS) { gRL.start(); gRR.start(); gSS = sRest; gCalNote.clear(); }
      if (down & SCE_CTRL_TRIANGLE) { gCal.sticksOn = 0; gCal.left = cal::Stick(); gCal.right = cal::Stick(); calSave(); }
      if (down & SCE_CTRL_SQUARE) { gCal.sticksOn = !gCal.sticksOn; calSave(); }
      break;
    case sRest: gRL.feed(pad.lx, pad.ly, dt); gRR.feed(pad.rx, pad.ry, dt); if (gRL.done() && gRR.done()) gSS = sSweepWait; break;
    case sSweepWait:
      if (down & SCE_CTRL_CROSS) { gEL.reset(); gER.reset(); gSweepT = 0.f; gSS = sSweep; }
      if (down & SCE_CTRL_TRIANGLE) stickFinish(false);
      break;
    case sSweep: gEL.feed(pad.lx, pad.ly); gER.feed(pad.rx, pad.ry); gSweepT += dt; if (gSweepT >= kSweepSeconds) stickFinish(true); break;
    case sReview:
      if ((down & SCE_CTRL_SQUARE) && gNewOk) { gCal.left = gNewL; gCal.right = gNewR; gCal.sticksOn = 1; calSave(); gSS = sIdle; }
      if (down & SCE_CTRL_CIRCLE) { gSS = sIdle; gCalNote = "discarded"; }
      break;
  }
}
static void stickLine(float y, const char* nm, const cal::Stick& s) {
  char b[160]; snprintf(b, sizeof b, "%s: centre %d,%d   deadzone %d   range x %d-%d  y %d-%d", nm, s.cx, s.cy, s.dead, s.loX, s.hiX, s.loY, s.hiY); text(40, y, pal::text, 0.72f, b);
}
static void drawStickCal(const SceCtrlData& pad) {
  text(40, 70, pal::rubellite, 1.2f, "Stick calibration"); char b[160];
  stickBox(150, 250, pad.lx, pad.ly, "Left raw"); stickBox(450, 250, pad.rx, pad.ry, "Right raw");
  float y = 380.f;
  switch (gSS) {
    case sIdle:
      text(40, 104, pal::text, 0.8f, gCal.sticksOn ? "Saved correction is ON" : "Saved correction is OFF");
      if (gCal.sticksOn) { stickLine(y, "Left ", gCal.left); stickLine(y + 24, "Right", gCal.right); }
      text(640, 150, pal::dim, 0.7f, "Cross: measure (hands off, then roll)"); text(640, 176, pal::dim, 0.7f, "Square: correction on / off"); text(640, 202, pal::dim, 0.7f, "Triangle: reset to none");
      text(640, 240, pal::dim, 0.65f, "Needs ur0:tai/zgcal.suprx under *ALL"); text(640, 262, pal::dim, 0.65f, "(this app always shows raw values)");
      break;
    case sRest: snprintf(b, sizeof b, "Hands off both sticks: measuring %.0f s", cal::RestStat::kSeconds - gRL.t); text(40, 104, pal::citrine, 0.85f, b); break;
    case sSweepWait: text(40, 104, pal::citrine, 0.85f, "Rest position measured."); text(40, 134, pal::text, 0.75f, "Cross, then roll BOTH sticks slowly around their outer edge for 8 s.");
      text(40, 160, pal::dim, 0.7f, "Triangle skips this and keeps the range at 0..255."); break;
    case sSweep: snprintf(b, sizeof b, "Roll both sticks around the edge: %.0f s", kSweepSeconds - gSweepT); text(40, 104, pal::citrine, 0.85f, b); break;
    case sReview: {
      text(40, 104, gNewOk ? pal::emerald : pal::ruby, 0.85f, gNewOk ? "Result (not saved yet)" : "Result looks wrong: a stick was not at rest or not pushed fully. Circle, then try again.");
      stickLine(y, "Left ", gNewL); stickLine(y + 24, "Right", gNewR);
      uint8_t lx = pad.lx, ly = pad.ly, rx = pad.rx, ry = pad.ry; cal::applyStick(gNewL, lx, ly); cal::applyStick(gNewR, rx, ry);
      snprintf(b, sizeof b, "Live after correction:  left %d,%d   right %d,%d", lx, ly, rx, ry); text(40, y + 56, pal::text, 0.75f, b);
      text(640, 150, pal::dim, 0.7f, gNewOk ? "Square: save and turn on" : "(cannot save)"); text(640, 176, pal::dim, 0.7f, "Circle: discard"); break; }
  }
  if (!gCalNote.empty()) text(40, 500, pal::dim, 0.7f, gCalNote.c_str());
}

// ---- motion --------------------------------------------------------------------------------------------------------------------------
static cal::MotionStat gMS; static int gMStage = 0;   // 0 idle, 1 measuring, 2 review
static void motionUpdate(unsigned down, float dt) {
  SceMotionState ms; memset(&ms, 0, sizeof ms); sceMotionGetState(&ms);
  const float g[3] = {ms.angularVelocity.x, ms.angularVelocity.y, ms.angularVelocity.z}, a[3] = {ms.acceleration.x, ms.acceleration.y, ms.acceleration.z};
  if (gMStage == 0) {
    if (down & SCE_CTRL_CROSS) { gMS.start(); gMStage = 1; gCalNote.clear(); }
    if (down & SCE_CTRL_TRIANGLE) { gCal.motionOn = 0; gCal.gyro[0] = gCal.gyro[1] = gCal.gyro[2] = 0.f; gCal.accel[0] = gCal.accel[1] = 0.f; calSave(); }
    if (down & SCE_CTRL_SQUARE) { gCal.motionOn = !gCal.motionOn; calSave(); }
  } else if (gMStage == 1) { gMS.feed(g, a, dt); if (gMS.done()) gMStage = 2; }
  else {
    if ((down & SCE_CTRL_SQUARE) && (gMS.still() || gMS.flat())) {
      if (gMS.still()) for (int i = 0; i < 3; ++i) gCal.gyro[i] = gMS.gyroMean(i);
      if (gMS.flat()) { gCal.accel[0] = gMS.accMean(0); gCal.accel[1] = gMS.accMean(1); }
      gCal.motionOn = 1; calSave(); gMStage = 0;
    }
    if (down & SCE_CTRL_CIRCLE) { gMStage = 0; gCalNote = "discarded"; }
  }
}
static void drawMotionCal() {
  text(40, 70, pal::rubellite, 1.2f, "Motion calibration"); char b[160];
  if (gMStage == 0) {
    text(40, 104, pal::text, 0.8f, gCal.motionOn ? "Saved correction is ON" : "Saved correction is OFF");
    snprintf(b, sizeof b, "Gyro bias %+.4f %+.4f %+.4f rad/s    level offset x %+.3f y %+.3f g", gCal.gyro[0], gCal.gyro[1], gCal.gyro[2], gCal.accel[0], gCal.accel[1]); text(40, 140, pal::text, 0.72f, b);
    text(40, 190, pal::text, 0.75f, "Lay the Vita on a flat table, screen up, and do not touch it."); text(40, 216, pal::dim, 0.7f, "Cross: measure 5 s    Square: correction on / off    Triangle: reset to none");
    text(40, 262, pal::dim, 0.65f, "The gyro bias is accepted only if it stayed still; the level offset only if it was lying flat (gravity on z).");
    text(40, 284, pal::dim, 0.65f, "Needs ur0:tai/zgcal.suprx under *ALL. Corrects acceleration and angular velocity, not the system's own orientation.");
  } else if (gMStage == 1) { snprintf(b, sizeof b, "Keep it still and flat: measuring %.0f s", cal::MotionStat::kSeconds - gMS.t); text(40, 104, pal::citrine, 0.85f, b); }
  else {
    snprintf(b, sizeof b, "Gyro mean %+.4f %+.4f %+.4f   wander %.4f %.4f %.4f rad/s", gMS.gyroMean(0), gMS.gyroMean(1), gMS.gyroMean(2), gMS.gyroStd(0), gMS.gyroStd(1), gMS.gyroStd(2)); text(40, 140, pal::text, 0.75f, b);
    snprintf(b, sizeof b, "Accelerometer mean %+.3f %+.3f %+.3f g", gMS.accMean(0), gMS.accMean(1), gMS.accMean(2)); text(40, 170, pal::text, 0.75f, b);
    text(40, 210, gMS.still() ? pal::emerald : pal::ruby, 0.8f, gMS.still() ? "Still: the gyro bias can be saved" : "It moved: the gyro bias is NOT usable");
    text(40, 240, gMS.flat() ? pal::emerald : pal::citrine, 0.8f, gMS.flat() ? "Flat: the level offset can be saved" : "Not flat: the level offset is left alone");
    text(40, 290, pal::dim, 0.7f, (gMS.still() || gMS.flat()) ? "Square: save and turn on    Circle: discard" : "Circle: discard, then try again");
  }
  if (!gCalNote.empty()) text(40, 500, pal::dim, 0.7f, gCalNote.c_str());
}

// ---- screen --------------------------------------------------------------------------------------------------------------------------
static const int kScrN = 5; static int gScr = 0; static bool gContrast = false; static float gScrHint = 6.f;
static const char* kScrNames[kScrN] = {"Near-black steps", "Near-white steps", "Smooth grey gradient", "Neutral greys (tint check)", "Colour bars"};
static void drawScreenSetup() {
  if (gScr == 0) { for (int i = 0; i < 16; ++i) { const int v = i; vita2d_draw_rectangle(i * 60.f, 0, 60, 544, pal::rgb(uint8_t(v), uint8_t(v), uint8_t(v))); } }
  else if (gScr == 1) { for (int i = 0; i < 16; ++i) { const int v = 240 + i; vita2d_draw_rectangle(i * 60.f, 0, 60, 544, pal::rgb(uint8_t(v), uint8_t(v), uint8_t(v))); } }
  else if (gScr == 2) { for (int x = 0; x < 960; ++x) { const int v = x * 255 / 959; vita2d_draw_rectangle(float(x), 0, 1, 544, pal::rgb(uint8_t(v), uint8_t(v), uint8_t(v))); } }
  else if (gScr == 3) { static const int g[4] = {51, 102, 153, 204}; for (int i = 0; i < 4; ++i) vita2d_draw_rectangle(i * 240.f, 0, 240, 544, pal::rgb(uint8_t(g[i]), uint8_t(g[i]), uint8_t(g[i]))); }
  else { static const uint32_t c[8] = {pal::rgb(255, 255, 255), pal::rgb(255, 255, 0), pal::rgb(0, 255, 255), pal::rgb(0, 255, 0), pal::rgb(255, 0, 255), pal::rgb(255, 0, 0), pal::rgb(0, 0, 255), pal::rgb(0, 0, 0)}; for (int i = 0; i < 8; ++i) vita2d_draw_rectangle(i * 120.f, 0, 120, 544, c[i]); }
  if (gScrHint > 0.f) {
    vita2d_draw_rectangle(0, 360, 960, 184, pal::withAlpha(pal::rgb(0, 0, 0), 0.8f)); char b[160];
    snprintf(b, sizeof b, "%s     colour-space mode: %s", kScrNames[gScr], gContrast ? "HIGH CONTRAST" : "default"); text(20, 392, pal::moonstone, 0.8f, b);
    text(20, 420, pal::moonstone, 0.7f, "Cross next pattern   Circle previous   Triangle toggle high-contrast mode   Square hide this");
    static const char* tips[kScrN] = {"Count the steps you can tell apart from black. Raise the system brightness if the first ones merge.", "Count the steps you can tell apart from white.",
      "Look for visible bands. A smooth ramp is good; the bands are the panel's own 8-bit steps.", "The four greys should look neutral. A tint is the panel's, and cannot be removed here.", "Compare the bars with high-contrast on and off."};
    text(20, 448, pal::dim, 0.65f, tips[gScr]);
    text(20, 470, pal::dim, 0.65f, "Brightness: use the system settings. The mode here lasts for this session; I could not confirm that it persists.");
    text(20, 492, pal::dim, 0.65f, "There is no gamma or white-point control on the Vita, so this page cannot colour-correct the screen.");
  }
}
static void screenUpdate(unsigned down, float dt) {
  gScrHint = gScrHint > 0.f ? std::max(0.f, gScrHint - dt) : 0.f;
  if (down & SCE_CTRL_CROSS) { gScr = (gScr + 1) % kScrN; gScrHint = 6.f; }
  if (down & SCE_CTRL_CIRCLE) { gScr = (gScr + kScrN - 1) % kScrN; gScrHint = 6.f; }
  if (down & SCE_CTRL_TRIANGLE) { gContrast = !gContrast; sceAVConfigSetDisplayColorSpaceMode(gContrast ? SCE_AVCONFIG_COLOR_SPACE_MODE_HIGH_CONTRAST : SCE_AVCONFIG_COLOR_SPACE_MODE_DEFAULT); gScrHint = 6.f; }
  if (down & SCE_CTRL_SQUARE) gScrHint = gScrHint > 0.f ? 0.f : 6.f;
}
