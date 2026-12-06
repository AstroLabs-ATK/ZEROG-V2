// Tests for include/zerog/fastscroll.h: tap = one row, hold accelerates, release resets, pages jump.
#include "harness.h"
#include "../include/zerog/fastscroll.h"
void run_fastscroll() {
  using zerog::FastScroll;
  { FastScroll f; const int a = f.step(true, false, true, false, 0.016f); const int b = f.step(false, false, false, false, 0.016f);
    TRUE_("FS1", "fastscroll", "a tap moves exactly one row and release stops it", a == 1 && b == 0); }
  { FastScroll f; f.step(true, false, true, false, 0.016f); int rows = 0; float t = 0; for (; t < 0.29f; t += 0.016f) rows += f.step(true, false, false, false, 0.016f);
    TRUE_("FS2", "fastscroll", "no repeat during the first 0.3 s hold delay", rows == 0); }
  { FastScroll f; auto run = [&](float secs) { int r = 0; for (float t = 0; t < secs; t += 0.016f) r += f.step(true, false, false, false, 0.016f); return r; };
    f.step(true, false, true, false, 0.016f); const int first = run(1.0f), second = run(1.0f), third = run(1.5f);
    TRUE_("FS3", "fastscroll", "holding speeds up: rows per second rise from the first second to later ones", first > 0 && second > first * 1.5 && third / 1.5 > second); }
  { FastScroll f; f.step(true, false, true, false, 0.016f); for (int i = 0; i < 100; ++i) f.step(true, false, false, false, 0.016f);
    f.step(false, false, false, false, 0.016f); const int a = f.step(true, false, true, false, 0.016f); int r = 0; for (int i = 0; i < 10; ++i) r += f.step(true, false, false, false, 0.016f);
    TRUE_("FS4", "fastscroll", "releasing resets the speed: the next press is one row then waits again", a == 1 && r == 0); }
  { FastScroll f; const int u = f.step(false, true, false, true, 0.016f);
    TRUE_("FS5", "fastscroll", "up moves negative", u == -1); }
  { FastScroll f; TRUE_("FS6", "fastscroll", "page buttons jump 10 rows either way", f.step(false, false, false, false, 0.016f, true, false) == 10 && f.step(false, false, false, false, 0.016f, false, true) == -10); }
  { FastScroll f; int worst = 0; f.step(true, false, true, false, 0.1f); for (int i = 0; i < 300; ++i) { int s = f.step(true, false, false, false, 0.1f); if (s > worst) worst = s; }
    TRUE_("FS7", "fastscroll", "even at a 0.1 s frame the step count per frame stays bounded", worst <= 16); }
}
