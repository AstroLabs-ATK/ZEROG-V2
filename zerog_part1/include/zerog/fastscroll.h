// RetroArch-style list scrolling: a tap moves one row, holding up or down repeats after a pause and speeds up the longer it is held.
// Platform-free (button state is passed in) so the timing is tested on the PC (tests/test_fastscroll.cpp).
#pragma once
namespace zerog {

struct FastScroll {
  float holdT[2] = {0.f, 0.f}, acc[2] = {0.f, 0.f};   // [0] = down, [1] = up
  // Returns the signed number of rows to move this frame (down positive). dt in seconds, clamp it before calling.
  // pageDown/pageUp are one-frame presses of a shoulder button (pass false where the button has another job); pageRows rows per press.
  int step(bool downHeld, bool upHeld, bool downPressed, bool upPressed, float dt, bool pageDown = false, bool pageUp = false, int pageRows = 10) {
    int n = 0;
    for (int k = 0; k < 2; ++k) {
      const bool held = k ? upHeld : downHeld, pressed = k ? upPressed : downPressed; const int sg = k ? -1 : 1;
      if (!held) { holdT[k] = 0.f; acc[k] = 0.f; continue; }
      if (pressed) { holdT[k] = 0.f; acc[k] = -0.30f; n += sg; continue; }
      holdT[k] += dt; acc[k] += dt;
      const float iv = holdT[k] < 0.8f ? 0.07f : (holdT[k] < 1.6f ? 0.035f : (holdT[k] < 2.6f ? 0.016f : 0.007f));
      while (acc[k] >= iv) { acc[k] -= iv; n += sg; }
    }
    if (pageDown) n += pageRows;
    if (pageUp) n -= pageRows;
    return n;
  }
};

}  // namespace zerog
