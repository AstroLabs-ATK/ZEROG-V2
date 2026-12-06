#include "harness.h"
#include "../vita/hud/app/hudmodel.h"
using namespace zghudapp;
void run_hudapp() {
  bool ok = true; unsigned s = 99;
  for (int i = 0; i < R_COUNT; ++i) { Config c; for (int k = 0; k < 300; ++k) { s = s * 1664525u + 1013904223u; adjust(c, i, int((s >> 24) % 3) - 1); Config t = c; zerog::hud::sanitize(t); ok = ok && !std::memcmp(&t, &c, sizeof c); char v[32]; valueText(c, i, v, sizeof v); if (i != R_SAVE) ok = ok && v[0]; } }
  TRUE_("HA1", "hudapp", "2400 random edits keep the config valid and every row printable", ok);
  Config c; adjust(c, R_SIDE, 1); adjust(c, R_SIDE, -1); adjust(c, R_SCALE, 1); adjust(c, R_SCALE, 1); adjust(c, R_SCALE, 1);
  TRUE_("HA2", "hudapp", "side toggles and size stops at 3x on left/right", c.corner == 0 && c.scale == 3);
}
