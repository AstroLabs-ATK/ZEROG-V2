// Host cost of the texture modules (percent of one core at 48 kHz). NOT the Vita.
#include <chrono>
#include <cstdio>
#include "zerog/texture.h"
#include "zerog/charrack.h"
using namespace zerog;
using namespace zerog::tex;
template <class M>
static void bench(const char* name, M& m) {
  const int n = 48000 * 30;
  Rng r(3);
  float acc = 0;
  auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < n; ++i) {
    float l = (r.uniform() - 0.5f) * 0.6f, rr = l;
    m.process(l, rr);
    acc += l;
  }
  const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  std::printf("%-28s %.3f %% of one core  (%g)\n", name, 100.0 * s / 30.0, double(acc));
}
int main() {
  const double fs = 48000;
  for (int on = 0; on < 2; ++on) {
    std::printf("-- %s --\n", on ? "enabled, amount 1" : "disabled");
    Wobble w; w.prepare(fs); w.setAmount(1); w.setEnabled(on); bench("Wobble", w);
    Dropout d; d.prepare(fs); d.setAmount(1); d.setEnabled(on); bench("Dropout", d);
    NoiseBed h; h.prepare(fs); h.setAmount(1); h.setEnabled(on); h.setType(0); bench("NoiseBed Hiss", h);
    NoiseBed t; t.prepare(fs); t.setAmount(1); t.setEnabled(on); t.setType(1); t.setMode(1); bench("NoiseBed Tape+Follow", t);
    NoiseBed u; u.prepare(fs); u.setAmount(1); u.setEnabled(on); u.setType(2); bench("NoiseBed Dust", u);
    Worn wn; wn.prepare(fs); wn.setAmount(1); wn.setEnabled(on); bench("Worn", wn);
    Vinyl vy; vy.prepare(fs); vy.setAmount(1); vy.setEnabled(on); bench("Vinyl", vy);
    GrainStutter gs; gs.prepare(fs); gs.setAmount(1); gs.setEnabled(on); bench("GrainStutter", gs);
    Rack k; k.prepare(fs); for (int s = 0; s < Rack::kSlots; ++s) { k.amount(s, 1); k.enable(s, on); } bench("Texture rack (all six)", k);
    chr::Leveler lv; lv.prepare(fs); lv.setAmount(1); lv.setEnabled(on); bench("Leveler", lv);
    chr::Tube tb; tb.prepare(fs); tb.setAmount(1); tb.setEnabled(on); bench("Tube (4x oversampled)", tb);
    chr::Iron ir; ir.prepare(fs); ir.setAmount(1); ir.setEnabled(on); bench("Iron", ir);
    chr::Tape tp; tp.prepare(fs); tp.setAmount(1); tp.setEnabled(on); bench("Tape", tp);
    chr::Comp cp; cp.prepare(fs); cp.setAmount(1); cp.setEnabled(on); bench("Comp", cp);
    chr::CharRack cr; cr.prepare(fs); for (int s = 0; s < chr::CharRack::kSlots; ++s) { cr.amount(s, 1); cr.enable(s, on); } bench("Character rack (all five)", cr);
  }
}
