// Tests for include/zerog/calib.h
#include <string>
#include "harness.h"
#include "zerog/calib.h"
using namespace zerog::cal;

void run_calib() {
  { Stick s; s.cx = 130; s.cy = 126; s.dead = 4;
    TRUE_("CB1", "calib", "inside the deadzone the stick reads exactly centre", mapAxis(131, 130, 4, 0, 255) == 128 && mapAxis(134, 130, 4, 0, 255) == 128 && mapAxis(126, 130, 4, 0, 255) == 128);
    TRUE_("CB2", "calib", "the ends still reach 0 and 255 and the centre side is continuous", mapAxis(255, 130, 4, 0, 255) == 255 && mapAxis(0, 130, 4, 0, 255) == 0 && mapAxis(135, 130, 4, 0, 255) >= 128 && mapAxis(135, 130, 4, 0, 255) <= 131 && mapAxis(125, 130, 4, 0, 255) <= 128 && mapAxis(125, 130, 4, 0, 255) >= 125);
    bool mono = true; int prev = -1; for (int v = 0; v < 256; ++v) { const int m = mapAxis(v, 130, 4, 0, 255); if (m < prev) mono = false; prev = m; } TRUE_("CB3", "calib", "the mapping never goes backwards as the stick moves", mono);
    bool mono2 = true; prev = -1; for (int v = 0; v < 256; ++v) { const int m = mapAxis(v, 120, 6, 12, 240); if (m < prev) mono2 = false; prev = m; } TRUE_("CB4", "calib", "monotonic with measured extremes, and those extremes map to the ends", mono2 && mapAxis(12, 120, 6, 12, 240) == 0 && mapAxis(240, 120, 6, 12, 240) == 255);
  }
  { Stick s; s.cx = 140; s.cy = 120; s.dead = 5; uint8_t x = 140, y = 120; applyStick(s, x, y); TRUE_("CB5", "calib", "a stick resting at its measured centre reads 128,128", x == 128 && y == 128);
    Stick bad; bad.cx = 10; uint8_t a = 99, b = 77; applyStick(bad, a, b); TRUE_("CB6", "calib", "an implausible setting changes nothing", a == 99 && b == 77);
    Stick narrow; narrow.hiX = 150; TRUE_("CB6b", "calib", "a range that is too narrow is rejected", !sane(narrow)); }
  { RestStat r; r.start(); for (int i = 0; i < 410 && r.running; ++i) r.feed(131 + (i % 3) - 1, 125 + (i % 2), 0.0125f);
    TRUE_("CB7", "calib", "5 s of rest give the mean position and a deadzone of wander + 2", r.done() && r.cx() == 131 && (r.cy() == 125 || r.cy() == 126) && proposeDead(r) >= 3 && proposeDead(r) <= 5);
    RestStat q; q.start(); for (int i = 0; i < 100; ++i) q.feed(128, 128, 0.0125f); TRUE_("CB8", "calib", "less than 5 s is not done", !q.done());
    RestStat w; w.start(); for (int i = 0; i < 410 && w.running; ++i) w.feed(i % 2 ? 100 : 160, 128, 0.0125f); TRUE_("CB9", "calib", "a stick that was being moved gets a capped deadzone, never huge", proposeDead(w) == 24); }
  { RestStat r; r.start(); for (int i = 0; i < 410 && r.running; ++i) r.feed(129, 127, 0.0125f); ExtentStat e; e.reset();
    for (int i = 0; i < 100; ++i) e.feed(int(128 + 125 * cosf(i * 0.0628f)), int(128 + 120 * sinf(i * 0.0628f)));
    const Stick s = makeStick(r, e, true); TRUE_("CB10", "calib", "a full roll sets the measured range, 2 counts in from the edge", s.loX <= 7 && s.hiX >= 246 && s.loY <= 12 && s.hiY >= 244 && sane(s));
    ExtentStat part; part.reset(); for (int i = 0; i < 100; ++i) part.feed(128 + (i % 10), 128); const Stick p = makeStick(r, part, true); TRUE_("CB11", "calib", "an incomplete roll leaves the range at 0..255", p.loX == 0 && p.hiX == 255 && p.loY == 0 && p.hiY == 255); }
  { Calib c; c.sticksOn = 1; c.left.cx = 131; c.left.dead = 4; seal(c); std::string f((const char*)&c, sizeof c); Calib o; TRUE_("CB12", "calib", "a saved file reads back identical", load(f.data(), f.size(), o) && o.left.cx == 131 && o.left.dead == 4 && o.sticksOn == 1);
    std::string g = f; g[10] ^= 0x40; Calib o2; o2.sticksOn = 1; TRUE_("CB13", "calib", "one flipped bit is refused and the result is the harmless default", !load(g.data(), g.size(), o2) && o2.sticksOn == 0);
    Calib o3; TRUE_("CB14", "calib", "a short or empty file is refused", !load(f.data(), 10, o3) && !load(nullptr, 0, o3));
    Calib big; big.motionOn = 1; big.gyro[0] = 0.9f; seal(big); std::string h((const char*)&big, sizeof big); Calib o4; TRUE_("CB15", "calib", "a gyro offset beyond 0.5 rad/s is refused as implausible", !load(h.data(), h.size(), o4));
    Calib nan; nan.motionOn = 1; nan.gyro[1] = NAN; seal(nan); std::string n2((const char*)&nan, sizeof nan); Calib o5; TRUE_("CB16", "calib", "a NaN offset is refused", !load(n2.data(), n2.size(), o5)); }
  { MotionStat m; m.start(); const float acc[3] = {0.02f, -0.03f, 1.0f}; for (int i = 0; i < 410 && m.running; ++i) { const float g[3] = {0.004f + 0.001f * (i % 3), -0.003f, 0.001f}; m.feed(g, acc, 0.0125f); }
    TRUE_("CB17", "calib", "a still, flat Vita gives a gyro bias and a level offset", m.done() && m.still() && m.flat() && fabsf(m.gyroMean(0) - 0.005f) < 0.002f && fabsf(m.accMean(1) + 0.03f) < 0.005f);
    MotionStat mv; mv.start(); for (int i = 0; i < 410 && mv.running; ++i) { const float g[3] = {i % 2 ? 0.5f : -0.5f, 0.f, 0.f}; const float a[3] = {0.f, 0.f, 1.f}; mv.feed(g, a, 0.0125f); }
    TRUE_("CB18", "calib", "a Vita that was being moved is not accepted as still", mv.done() && !mv.still());
    MotionStat tl; tl.start(); for (int i = 0; i < 410 && tl.running; ++i) { const float g[3] = {0, 0, 0}; const float a[3] = {0.5f, 0.f, 0.86f}; tl.feed(g, a, 0.0125f); } TRUE_("CB19", "calib", "a tilted Vita is not taken as the flat reference", tl.still() && !tl.flat()); }
  { Calib c; c.motionOn = 1; c.gyro[0] = 0.004f; c.accel[1] = -0.03f; float g[3] = {0.004f, 0.f, 0.f}, a[3] = {0.f, -0.03f, 1.f}; applyMotion(c, g, a);
    TRUE_("CB20", "calib", "applying the offsets brings a still reading to zero and level", fabsf(g[0]) < 1e-6f && fabsf(a[1]) < 1e-6f && a[2] == 1.f);
    Calib off; float g2[3] = {0.1f, 0, 0}; applyMotion(off, g2, nullptr); TRUE_("CB21", "calib", "motion correction off leaves the reading alone", g2[0] == 0.1f); }
  { float a[3] = {0.f, 0.f, 1.f}, p, r; tilt(a, p, r); TRUE_("CB22", "calib", "flat reads 0 pitch and 0 roll", fabsf(p) < 0.01f && fabsf(r) < 0.01f);
    float b[3] = {0.f, 0.5f, 0.866f}; tilt(b, p, r); TRUE_("CB23", "calib", "a 30 degree tip about x reads 30 degrees pitch", fabsf(p - 30.f) < 0.5f); }
}
