// Prints analyzer readings and scene checksums for a fixed signal; demo/player_parity.js must reproduce them.
#include <cmath>
#include <cstdio>
#include <vector>
#include "zerog/vis.h"
using namespace zerog;
static double sum(const vis::PrimList& l) { double s = 0; for (int i = 0; i < l.size(); ++i) { const vis::Prim& p = l.at(i); s += double(p.x0) + 3.0 * p.y0 + 5.0 * p.x1 + 7.0 * p.y1; } return s; }
int main() {
  analyze::Analyzer a; a.init(48000.f); vis::Synthwave sw; vis::Tunnel tu; vis::Console co; vis::PrimList l, lastCo;
  const double pi = 3.14159265358979323846; size_t n = 0; std::vector<float> blk(800 * 2); vis::PrimList lastSw, lastTu;
  for (int f = 0; f < 120; ++f) {
    for (int i = 0; i < 800; ++i, ++n) { const double t = double(n) / 48000.0; const double env = 0.5 + 0.5 * std::sin(2 * pi * 1.5 * t); blk[2 * i] = float(0.4 * env * std::sin(2 * pi * 440 * t) + 0.2 * std::sin(2 * pi * 3000 * t)); blk[2 * i + 1] = float(0.4 * env * std::sin(2 * pi * 440 * t + 0.4) + 0.1 * std::sin(2 * pi * 5000 * t)); }
    a.push(blk.data(), 800); a.update(1.f / 60.f); lastSw.clear(); lastTu.clear(); sw.frame(a.read(), 1.f / 60.f, lastSw); lastCo.clear(); co.frame(a.read(), 1.f / 60.f, lastCo); tu.frame(a.read(), 1.f / 60.f, lastTu);
  }
  const analyze::Readout& r = a.read(); printf("bands"); for (int i = 0; i < analyze::kBands; ++i) printf(" %.6f", r.bands[i]);
  printf("\nlevels %.5f %.5f %.5f %.6f %.6f\n", r.peakDb, r.rmsDb, r.peakHoldDb, r.correlation, r.width);
  printf("co %d %.3f\nsw %d %.3f\ntu %d %.3f\n", lastCo.size(), sum(lastCo), lastSw.size(), sum(lastSw), lastTu.size(), sum(lastTu));
  vis::PrimList sc; vis::drawSoundCheck(sc, r, 600, 60, 340, 380); printf("sc %d %.3f\n", sc.size(), sum(sc));
}
