// Tests for include/zerog/devtest.h
#include <cmath>
#include "harness.h"
#include "zerog/devtest.h"
using namespace zerog::devtest;
void run_devtest() {
  { StickRest r; r.start(); for (int i = 0; i < 410; ++i) r.feed(128, 127, 0.0125f);
    TRUE_("DT1", "devtest", "a still stick at centre gives OK after 5 s", r.done() && r.worst() <= 1 && driftClass(r.worst()) == 0 && r.centreOffset() <= 1); }
  { StickRest r; r.start(); for (int i = 0; i < 410; ++i) r.feed(141, 128, 0.0125f);
    TRUE_("DT2", "devtest", "a stick resting 13 counts off centre is reported as slight drift, 25 off as drifting", r.worst() == 13 && driftClass(r.worst()) == 1 && driftClass(25) == 2 && r.centreOffset() == 13); }
  { StickRest r; r.start(); r.feed(128, 128, 1.f);
    TRUE_("DT3", "devtest", "the measurement is not done before 5 s, and values outside 0..255 are clamped", !r.done() && (r.feed(-50, 900, 0.f), r.maxY == 255 && r.minX == 0)); }
  { StickRest r; r.feed(50, 50, 10.f); TRUE_("DT4", "devtest", "feeding a stopped measurement does nothing", r.n == 0 && !r.done() && r.worst() == 0); }
  { std::vector<Mark> m; bool ok = addMark(m, 'D', 10, 20) && addMark(m, 'B', 959, 543) && addMark(m, 'D', 10, 20);
    TRUE_("DT5", "devtest", "marking the same pixel twice keeps one mark", ok && m.size() == 2);
    ok = !addMark(m, 'X', 5, 5) && !addMark(m, 'D', -1, 5) && !addMark(m, 'D', 960, 5) && !addMark(m, 'D', 5, 544); TRUE_("DT6", "devtest", "off-screen positions and unknown kinds are refused", ok && m.size() == 2);
    std::vector<Mark> f; for (int i = 0; i < 100; ++i) addMark(f, 'D', i, i); TRUE_("DT7", "devtest", "at most 64 marks", f.size() == 64);
    addMark(m, 'D', 100, 100); TRUE_("DT8", "devtest", "removing near a spot removes only marks within the radius", removeNear(m, 12, 22, 3) == 1 && m.size() == 2 && removeNear(m, 400, 400, 3) == 0); }
  { std::vector<Mark> m; addMark(m, 'D', 10, 20); addMark(m, 'B', 300, 400); addMark(m, 'D', 959, 543); const std::string s = serialize(m); const auto back = parse(s);
    bool same = back.size() == m.size(); for (size_t i = 0; same && i < m.size(); ++i) same = back[i].kind == m[i].kind && back[i].x == m[i].x && back[i].y == m[i].y;
    TRUE_("DT9", "devtest", "the pixel file reads back exactly what was saved", same);
    const auto hudList = zerog::hud::PixelList::parse(s.data(), s.size());
    TRUE_("DT10", "devtest", "the HUD reads the same file and takes only the dark dots", hudList.n == 2 && hudList.x[0] == 10 && hudList.y[0] == 20 && hudList.x[1] == 959 && hudList.y[1] == 543); }
  { auto m = parse("# c\nD 5 6\nD x 6\nD 5\nB 7 8 extra\nD 5 6\nQ 1 1\nD 99999 1\n\n");
    TRUE_("DT11", "devtest", "a hand-edited or damaged file keeps the good lines only", m.size() == 2 && m[0].x == 5 && m[1].kind == 'B' && m[1].x == 7); }
  { int x = 3, y = 3; moveCursor(x, y, -10, -10); bool a = x == 0 && y == 0; moveCursor(x, y, 5000, 5000); TRUE_("DT12", "devtest", "the cursor stays on the screen", a && x == 959 && y == 543); }
}
