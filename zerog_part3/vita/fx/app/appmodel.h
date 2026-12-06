// Settings-screen model for the ZERO-G FX app: a flat list of rows, each adjusted with left/right (or toggled with cross).
// Platform-free so it is tested on the PC (tests/test_fxapp.cpp). Every change goes through sanitize().
#pragma once
#include <cstdio>
#include "zerog/fxchain.h"

namespace zgfxapp {
namespace fx = ::zerog::fx;

enum RowKind { Toggle, Slider, Choice, Action };
struct Row { const char* name; RowKind kind; float lo, hi, step; int choices; int id; };

enum Id {
  R_ENABLE, R_PRESET, R_TRIM, R_OUT,
  R_B0G, R_B0F, R_B1G, R_B1F, R_B2G, R_B2F, R_B3G, R_B3F, R_B4G, R_B4F,
  R_LEV_ON, R_LEV_AMT, R_TUBE_ON, R_TUBE_AMT, R_TUBE_COLOUR, R_TUBE_MODE, R_IRON_ON, R_IRON_AMT, R_TAPE_ON, R_TAPE_AMT, R_COMP_ON, R_COMP_AMT, R_COMP_CHAR,
  R_WIDTH, R_MONO, R_XFEED, R_LIMITER, R_DITHER, R_GOVERNOR, R_BUDGET, R_USB, R_SAVE, R_COUNT
};

static const Row kRows[R_COUNT] = {
  {"Effects", Toggle, 0, 1, 1, 2, R_ENABLE},
  {"Preset", Choice, 0, 0, 1, fx::kPresets, R_PRESET},
  {"Input trim dB", Slider, -24, 12, 0.5f, 0, R_TRIM},
  {"Output gain dB", Slider, -24, 12, 0.5f, 0, R_OUT},
  {"EQ low shelf dB", Slider, -12, 12, 0.5f, 0, R_B0G}, {"EQ low shelf Hz", Slider, 20, 400, 5, 0, R_B0F},
  {"EQ band 2 dB", Slider, -12, 12, 0.5f, 0, R_B1G},     {"EQ band 2 Hz", Slider, 60, 1500, 10, 0, R_B1F},
  {"EQ band 3 dB", Slider, -12, 12, 0.5f, 0, R_B2G},     {"EQ band 3 Hz", Slider, 200, 6000, 50, 0, R_B2F},
  {"EQ band 4 dB", Slider, -12, 12, 0.5f, 0, R_B3G},     {"EQ band 4 Hz", Slider, 1000, 12000, 100, 0, R_B3F},
  {"EQ high shelf dB", Slider, -12, 12, 0.5f, 0, R_B4G}, {"EQ high shelf Hz", Slider, 2000, 16000, 250, 0, R_B4F},
  {"Leveler", Toggle, 0, 1, 1, 2, R_LEV_ON}, {"Leveler amount", Slider, 0, 1, 0.05f, 0, R_LEV_AMT},
  {"Tube", Toggle, 0, 1, 1, 2, R_TUBE_ON}, {"Tube amount", Slider, 0, 1, 0.05f, 0, R_TUBE_AMT},
  {"Tube colour", Choice, 0, 0, 1, 5, R_TUBE_COLOUR}, {"Tube quality", Choice, 0, 0, 1, 6, R_TUBE_MODE},
  {"Iron (transformer)", Toggle, 0, 1, 1, 2, R_IRON_ON}, {"Iron amount", Slider, 0, 1, 0.05f, 0, R_IRON_AMT},
  {"Tape", Toggle, 0, 1, 1, 2, R_TAPE_ON}, {"Tape amount", Slider, 0, 1, 0.05f, 0, R_TAPE_AMT},
  {"Compressor", Toggle, 0, 1, 1, 2, R_COMP_ON}, {"Compressor amount", Slider, 0, 1, 0.05f, 0, R_COMP_AMT}, {"Compressor character", Choice, 0, 0, 1, 3, R_COMP_CHAR},
  {"Stereo width", Slider, 0, 2, 0.05f, 0, R_WIDTH}, {"Mono", Toggle, 0, 1, 1, 2, R_MONO}, {"Headphone crossfeed", Slider, 0, 0.5f, 0.025f, 0, R_XFEED},
  {"Limiter (-1 dBFS)", Toggle, 0, 1, 1, 2, R_LIMITER}, {"Dither", Toggle, 0, 1, 1, 2, R_DITHER},
  {"Load guard", Toggle, 0, 1, 1, 2, R_GOVERNOR}, {"Load budget", Slider, 0.3f, 1.2f, 0.05f, 0, R_BUDGET},
  {"USB bridge (audio to/from a USB host)", Toggle, 0, 1, 1, 2, R_USB},
  {"Save settings", Action, 0, 0, 0, 0, R_SAVE},
};

inline const char* tubeModeName(int m) {
  static const char* n[6] = {"1x plain", "ADAA", "ADAA + 6k split", "ADAA + dynamic split", "2x oversample", "4x oversample"};
  return n[m < 0 ? 0 : (m > 5 ? 5 : m)];
}
inline const char* tubeColourName(int m) { static const char* n[5] = {"Clean", "Warm", "Crunch", "Bright", "Fat"}; return n[m < 0 ? 0 : (m > 4 ? 4 : m)]; }
inline const char* compCharName(int m) { static const char* n[3] = {"Smooth", "Punchy", "Grab"}; return n[m < 0 ? 0 : (m > 2 ? 2 : m)]; }

inline float get(const fx::Params& p, int id) {
  switch (id) {
    case R_ENABLE: return p.enabled; case R_PRESET: return p.preset; case R_TRIM: return p.trimDb; case R_OUT: return p.outDb;
    case R_B0G: return p.eq[0].gainDb; case R_B0F: return p.eq[0].hz; case R_B1G: return p.eq[1].gainDb; case R_B1F: return p.eq[1].hz;
    case R_B2G: return p.eq[2].gainDb; case R_B2F: return p.eq[2].hz; case R_B3G: return p.eq[3].gainDb; case R_B3F: return p.eq[3].hz;
    case R_B4G: return p.eq[4].gainDb; case R_B4F: return p.eq[4].hz;
    case R_LEV_ON: return p.modOn[0]; case R_LEV_AMT: return p.modAmt[0]; case R_TUBE_ON: return p.modOn[1]; case R_TUBE_AMT: return p.modAmt[1];
    case R_TUBE_COLOUR: return p.modSel[1]; case R_TUBE_MODE: return p.tubeMode; case R_IRON_ON: return p.modOn[2]; case R_IRON_AMT: return p.modAmt[2];
    case R_TAPE_ON: return p.modOn[3]; case R_TAPE_AMT: return p.modAmt[3]; case R_COMP_ON: return p.modOn[4]; case R_COMP_AMT: return p.modAmt[4];
    case R_COMP_CHAR: return p.modSel[4]; case R_WIDTH: return p.width; case R_MONO: return p.mono; case R_XFEED: return p.crossfeed;
    case R_LIMITER: return p.limiter; case R_DITHER: return p.dither; case R_GOVERNOR: return p.governor; case R_BUDGET: return p.budget; case R_USB: return p.usb;
  }
  return 0;
}
inline void set(fx::Params& p, int id, float v) {
  const Row& r = kRows[id];
  const int iv = int(v < 0 ? v - 0.5f : v + 0.5f);
  if (r.kind == Slider) v = fx::clampf(v, r.lo, r.hi);
  switch (id) {
    case R_ENABLE: p.enabled = iv ? 1 : 0; break;
    case R_PRESET: fx::applyPreset(p, iv); p.preset = uint8_t(iv < 0 ? 0 : (iv >= fx::kPresets ? fx::kPresets - 1 : iv)); break;
    case R_TRIM: p.trimDb = v; break; case R_OUT: p.outDb = v; break;
    case R_B0G: p.eq[0].gainDb = v; break; case R_B0F: p.eq[0].hz = v; break; case R_B1G: p.eq[1].gainDb = v; break; case R_B1F: p.eq[1].hz = v; break;
    case R_B2G: p.eq[2].gainDb = v; break; case R_B2F: p.eq[2].hz = v; break; case R_B3G: p.eq[3].gainDb = v; break; case R_B3F: p.eq[3].hz = v; break;
    case R_B4G: p.eq[4].gainDb = v; break; case R_B4F: p.eq[4].hz = v; break;
    case R_LEV_ON: p.modOn[0] = iv ? 1 : 0; break; case R_LEV_AMT: p.modAmt[0] = v; break;
    case R_TUBE_ON: p.modOn[1] = iv ? 1 : 0; break; case R_TUBE_AMT: p.modAmt[1] = v; break;
    case R_TUBE_COLOUR: p.modSel[1] = uint8_t(iv < 0 ? 0 : iv); break; case R_TUBE_MODE: p.tubeMode = uint8_t(iv < 0 ? 0 : iv); break;
    case R_IRON_ON: p.modOn[2] = iv ? 1 : 0; break; case R_IRON_AMT: p.modAmt[2] = v; break;
    case R_TAPE_ON: p.modOn[3] = iv ? 1 : 0; break; case R_TAPE_AMT: p.modAmt[3] = v; break;
    case R_COMP_ON: p.modOn[4] = iv ? 1 : 0; break; case R_COMP_AMT: p.modAmt[4] = v; break; case R_COMP_CHAR: p.modSel[4] = uint8_t(iv < 0 ? 0 : iv); break;
    case R_WIDTH: p.width = v; break; case R_MONO: p.mono = iv ? 1 : 0; break; case R_XFEED: p.crossfeed = v; break;
    case R_LIMITER: p.limiter = iv ? 1 : 0; break; case R_DITHER: p.dither = iv ? 1 : 0; break; case R_GOVERNOR: p.governor = iv ? 1 : 0; break; case R_BUDGET: p.budget = v; break; case R_USB: p.usb = iv ? 1 : 0; break;
    default: return;
  }
  fx::sanitize(p);   // clamps everything (stage selectors included); the header is always valid here
}
// dir = -1 / +1 for left/right, 0 for cross (toggle / activate). Returns true if the parameters changed.
inline bool adjust(fx::Params& p, int id, int dir, bool fine = false) {
  const Row& r = kRows[id];
  const float cur = get(p, id);
  switch (r.kind) {
    case Toggle: if (dir == 0 || dir) { set(p, id, cur != 0 ? 0.f : 1.f); return true; } return false;
    case Slider: { const float s = r.step * (fine ? 0.2f : 1.f) * (dir ? float(dir) : 0.f); if (s == 0) return false; set(p, id, cur + s); return get(p, id) != cur; }
    case Choice: { if (!dir) dir = 1; int n = r.choices; int v = (int(cur) + dir + n) % n; set(p, id, float(v)); return true; }
    default: return false;
  }
}
inline void valueText(const fx::Params& p, int id, char* out, size_t n) {
  const Row& r = kRows[id];
  const float v = get(p, id);
  if (r.kind == Toggle) std::snprintf(out, n, "%s", v != 0 ? "ON" : "off");
  else if (id == R_PRESET) std::snprintf(out, n, "%s", fx::presetName(int(v)));
  else if (id == R_TUBE_MODE) std::snprintf(out, n, "%s", tubeModeName(int(v)));
  else if (id == R_TUBE_COLOUR) std::snprintf(out, n, "%s", tubeColourName(int(v)));
  else if (id == R_COMP_CHAR) std::snprintf(out, n, "%s", compCharName(int(v)));
  else if (r.kind == Slider) std::snprintf(out, n, r.hi <= 2.f ? "%.2f" : (r.hi > 100 ? "%.0f" : "%+.1f"), v);
  else out[0] = 0;
}
}  // namespace zgfxapp
