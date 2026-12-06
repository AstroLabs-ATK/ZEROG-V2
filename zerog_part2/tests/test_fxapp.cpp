// Tests for vita/fx/app/appmodel.h: every row reads back what it writes, adjusting never yields an invalid parameter set.
#include "harness.h"
#include "../vita/fx/app/appmodel.h"
using namespace zgfxapp;
void run_fxapp() {
  fx::Params base = fx::defaults();
  // FA1 row table is consistent
  { bool ok = true; for (int i = 0; i < R_COUNT; ++i) ok = ok && kRows[i].id == i;
    TRUE_("FA1", "fxapp", "row table ids match their positions", ok); }
  // FA2 every row: left/right/cross hundreds of times never breaks the parameter set and stays within the row's range
  { bool ok = true; unsigned s = 12345;
    for (int i = 0; i < R_COUNT; ++i) { fx::Params p = base;
      for (int k = 0; k < 400; ++k) { s = s * 1664525u + 1013904223u; int d = int((s >> 24) % 3) - 1; adjust(p, i, d, (s >> 20) & 1);
        fx::Params q = p; ok = ok && fx::sanitize(q) && std::memcmp(&q, &p, sizeof q) == 0; if (kRows[i].kind == Slider) { float v = get(p, i); ok = ok && v >= kRows[i].lo - 1e-3f && v <= kRows[i].hi + 1e-3f; } } }
    TRUE_("FA2", "fxapp", "2.4 thousand random edits across all rows keep the parameters valid and in range", ok); }
  // FA3 toggles and choices
  { fx::Params p = base; adjust(p, R_ENABLE, 0); bool a = p.enabled == 1; adjust(p, R_ENABLE, 0); a = a && p.enabled == 0;
    for (int k = 0; k < fx::kPresets; ++k) adjust(p, R_PRESET, 1);
    a = a && p.preset == 0;   // a full cycle wraps
    for (int k = 0; k < 6; ++k) adjust(p, R_TUBE_MODE, 1);
    a = a && p.tubeMode == base.tubeMode;
    TRUE_("FA3", "fxapp", "toggles flip, choices wrap around a full cycle", a); }
  // FA4 a preset keeps the user's enable, trim and output settings
  { fx::Params p = base; set(p, R_ENABLE, 1); set(p, R_TRIM, -3.f); set(p, R_OUT, 2.f); set(p, R_PRESET, 3);
    TRUE_("FA4", "fxapp", "choosing a preset keeps enabled, trim and output gain", p.enabled == 1 && p.trimDb == -3.f && p.outDb == 2.f && p.preset == 3); }
  // FA5 text formatting fits and is non-empty
  { bool ok = true; char t[48]; for (int i = 0; i < R_SAVE; ++i) { valueText(base, i, t, sizeof t); ok = ok && t[0] != 0; }
    TRUE_("FA5", "fxapp", "every settable row has a readable value text", ok); }
  // FA6 an out-of-range value is clamped, NaN is rejected
  { fx::Params p = base; set(p, R_TRIM, 1000.f); bool a = p.trimDb == 12.f; set(p, R_TRIM, NAN); a = a && p.trimDb == p.trimDb;
    TRUE_("FA6", "fxapp", "out-of-range and NaN values are clamped", a); }
}
