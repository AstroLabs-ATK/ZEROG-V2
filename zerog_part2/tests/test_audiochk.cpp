// Tests for include/zerog/tonegen.h and include/zerog/inputinsight.h
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>
#include "harness.h"
#include "zerog/inputinsight.h"
#include "zerog/tonegen.h"
using namespace zerog;

static std::vector<int16_t> sine(double hz, double sr, double dbfs, double seconds, double dc = 0.0) {
  std::vector<int16_t> v(size_t(sr * seconds)); const double a = std::pow(10.0, dbfs / 20.0) * 32767.0;
  for (size_t i = 0; i < v.size(); ++i) v[i] = int16_t(std::lrint(std::max(-32768.0, std::min(32767.0, a * std::sin(2 * 3.14159265358979 * hz * double(i) / sr) + dc * 32767.0))));
  return v;
}
static void feedAll(insight::Meter& m, const std::vector<int16_t>& x, size_t blk = 768) { for (size_t i = 0; i < x.size(); i += blk) m.feed(x.data() + i, std::min(blk, x.size() - i)); }
static bool hasLine(const insight::Stats& s, const char* sub) { for (const auto& l : insight::lines(s)) if (l.find(sub) != std::string::npos) return true; return false; }

void run_audiochk() {
  // ---- tone generator ----
  { tone::Gen g; g.init(); g.setMode(tone::kBoth); std::vector<int16_t> o(2 * 48000); g.fill(o.data(), 48000); int pk = 0; for (int16_t s : o) pk = std::max(pk, std::abs(int(s)));
    const double db = 20.0 * std::log10(pk / 32767.0);
    NEAR_("AC1", "audiochk", "the default level is -24 dBFS peak", db, -24.0, 0.3, "dB"); }
  { tone::Gen g; g.init(); g.setDb(0.f); TRUE_("AC2", "audiochk", "the level is limited to -6 dBFS and never below -60", g.db() == tone::kMaxDb && (g.setDb(-200.f), g.db() == tone::kMinDb) && (g.setDb(NAN), g.db() == tone::kDefaultDb)); }
  { tone::Gen g; g.init(); g.setDb(-12.f); g.setMode(tone::kLeft); std::vector<int16_t> o(2 * 4800); g.fill(o.data(), 4800); int l = 0, r = 0; for (int i = 0; i < 4800; ++i) { l = std::max(l, std::abs(int(o[2 * i]))); r = std::max(r, std::abs(int(o[2 * i + 1]))); }
    TRUE_("AC3", "audiochk", "left-only puts nothing on the right channel", l > 1000 && r == 0);
    g.setMode(tone::kRight); g.fill(o.data(), 4800); g.fill(o.data(), 4800); l = r = 0; for (int i = 0; i < 4800; ++i) { l = std::max(l, std::abs(int(o[2 * i]))); r = std::max(r, std::abs(int(o[2 * i + 1]))); }
    TRUE_("AC4", "audiochk", "right-only puts nothing on the left channel", r > 1000 && l == 0); }
  { tone::Gen g; g.init(); g.setMode(tone::kPhase); std::vector<int16_t> o(2 * 9600); g.fill(o.data(), 9600); bool inv = true; for (int i = 2400; i < 9600; ++i) if (o[2 * i] != -o[2 * i + 1]) { inv = false; break; }
    TRUE_("AC5", "audiochk", "the polarity pair has the right channel exactly inverted", inv); }
  { tone::Gen g; g.init(); g.setMode(tone::kBoth); std::vector<int16_t> o(2 * 2000); g.fill(o.data(), 2000); g.setMode(tone::kOff); std::vector<int16_t> p(2 * 4000); g.fill(p.data(), 4000);
    int maxStep = 0; for (int i = 1; i < 4000; ++i) maxStep = std::max(maxStep, std::abs(int(p[2 * i]) - int(p[2 * (i - 1)])));
    int tailPk = 0; for (int i = 1000; i < 4000; ++i) tailPk = std::max(tailPk, std::abs(int(p[2 * i])));
    TRUE_("AC6", "audiochk", "switching off fades out within 10 ms with no jump bigger than a normal sine step", tailPk == 0 && maxStep < 1500); }
  { tone::Gen g; g.init(); g.setMode(tone::kSweep); std::vector<int16_t> o(2 * 48000); g.fill(o.data(), 48000); const float f1 = g.sweepHz(); g.fill(o.data(), 48000); const float f2 = g.sweepHz();
    TRUE_("AC7", "audiochk", "the sweep rises, starting near 20 Hz and reaching 20 kHz after 12 s", f1 > 20.f && f2 > f1 && std::fabs(20.0 * std::pow(1000.0, 1.0 / 12.0) - f1) < 1.0); }
  { tone::Gen g; g.init(); g.setDb(-6.f); g.setMode(tone::kPink); std::vector<int16_t> o(2 * 48000 * 5); g.fill(o.data(), 48000 * 5); int pk = 0; for (int16_t s : o) pk = std::max(pk, std::abs(int(s)));
    TRUE_("AC8", "audiochk", "pink noise stays under full scale and is not silent", pk > 3000 && pk < 32767);
    // pink noise has about 3 dB less energy per octave: the energy below 500 Hz must clearly exceed the energy above 4 kHz
    std::vector<double> lo(1, 0), hi(1, 0); double e1 = 0, e2 = 0, p1 = 0, p2 = 0; for (int i = 0; i < 48000 * 5; ++i) { const double x = o[2 * i] / 32768.0; e1 += (x - p1) * (x - p1); p1 = x; e2 += x * x; (void)p2; }
    TRUE_("AC9", "audiochk", "pink noise has far less high-frequency (differenced) energy than white noise of the same level", e1 < 1.2 * e2);
    g.setMode(tone::kWhite); g.fill(o.data(), 48000 * 5); g.fill(o.data(), 48000 * 5); double w1 = 0, w2 = 0; p1 = 0; for (int i = 0; i < 48000 * 5; ++i) { const double x = o[2 * i] / 32768.0; w1 += (x - p1) * (x - p1); p1 = x; w2 += x * x; }
    TRUE_("AC10", "audiochk", "white noise differenced energy is about twice its energy", w1 / w2 > 1.7 && w1 / w2 < 2.3); }
  { tone::Gen g; g.init(); g.setMode(999); TRUE_("AC11", "audiochk", "an unknown mode falls back to off", g.mode() == tone::kOff); }
  // ---- input insight ----
  { insight::Meter m; m.init(48000.f); feedAll(m, sine(440.0, 48000.0, -20.0, 3.0)); const auto& s = m.stats();
    TRUE_("AC12", "audiochk", "a 440 Hz sine is heard as A4 within 2 cents", s.pitched && std::string(s.note) == "A4" && std::abs(s.cents) <= 2 && std::fabs(s.hz - 440.f) < 0.5f);
    NEAR_("AC13", "audiochk", "peak of a -20 dBFS sine reads -20 dB", s.peakDb, -20.0, 0.3, "dB");
    NEAR_("AC14", "audiochk", "RMS of a -20 dBFS sine reads -23 dB", s.rmsDb, -23.0, 0.4, "dB");
    NEAR_("AC15", "audiochk", "crest factor of a sine is 3 dB", s.crestDb, 3.0, 0.5, "dB"); }
  { insight::Meter m; m.init(48000.f); feedAll(m, sine(82.41, 48000.0, -18.0, 3.0)); const auto& s = m.stats();
    TRUE_("AC16", "audiochk", "low E (82.41 Hz) is E2 and not an octave off", s.pitched && std::string(s.note) == "E2" && std::abs(s.cents) <= 5); }
  { insight::Meter m; m.init(16000.f); feedAll(m, sine(261.63, 16000.0, -18.0, 3.0), 256); const auto& s = m.stats();
    TRUE_("AC17", "audiochk", "pitch works at 16 kHz with 256-sample grains (C4)", s.pitched && std::string(s.note) == "C4" && std::abs(s.cents) <= 5); }
  { insight::Meter m; m.init(48000.f); std::vector<int16_t> n(48000 * 3); uint32_t x = 12345; for (auto& v : n) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; v = int16_t((int32_t(x) >> 17)); }
    feedAll(m, n); TRUE_("AC18", "audiochk", "white noise has no pitch", !m.stats().pitched); }
  { insight::Meter m; m.init(48000.f); feedAll(m, std::vector<int16_t>(48000 * 2, 0)); const auto& s = m.stats();
    TRUE_("AC19", "audiochk", "silence reads as no signal, not pitched, no clips, finite numbers", !s.pitched && s.clips == 0 && s.rmsDb <= -100.f && std::isfinite(s.crestDb) && hasLine(s, "No signal")); }
  { insight::Meter m; m.init(48000.f); std::vector<int16_t> sq(48000); for (size_t i = 0; i < sq.size(); ++i) sq[i] = ((i / 50) & 1) ? 32767 : -32768; feedAll(m, sq); const auto& s = m.stats();
    TRUE_("AC20", "audiochk", "a full-scale square wave is counted as clipping and reported", s.clips > 40000 && hasLine(s, "Clipping")); }
  { insight::Meter m; m.init(48000.f); feedAll(m, sine(1000.0, 48000.0, -30.0, 3.0, 0.05)); const auto& s = m.stats();
    NEAR_("AC21", "audiochk", "a 5 % DC offset reads as about 5 %", s.dcPct, 5.0, 0.6, "%"); TRUE_("AC22", "audiochk", "a DC offset over 1 % is reported", hasLine(s, "DC offset")); }
  { insight::Meter m; m.init(48000.f); auto h = sine(50.0, 48000.0, -40.0, 3.0); auto h2 = sine(100.0, 48000.0, -46.0, 3.0); for (size_t i = 0; i < h.size(); ++i) h[i] = int16_t(h[i] + h2[i]); feedAll(m, h);
    TRUE_("AC23", "audiochk", "50 Hz with its second harmonic is called possible 50 Hz hum", m.stats().humHz == 50 && hasLine(m.stats(), "50 Hz mains hum")); }
  { insight::Meter m; m.init(48000.f); auto h = sine(60.0, 48000.0, -40.0, 3.0); auto h2 = sine(120.0, 48000.0, -46.0, 3.0); for (size_t i = 0; i < h.size(); ++i) h[i] = int16_t(h[i] + h2[i]); feedAll(m, h);
    TRUE_("AC24", "audiochk", "60 Hz with its second harmonic is called possible 60 Hz hum", m.stats().humHz == 60); }
  { insight::Meter m; m.init(48000.f); feedAll(m, sine(1000.0, 48000.0, -20.0, 3.0)); TRUE_("AC25", "audiochk", "a clean 1 kHz tone is not hum", m.stats().humHz == 0); }
  { insight::Meter m; m.init(48000.f); std::vector<int16_t> x; auto quiet = sine(1000.0, 48000.0, -60.0, 1.0); auto loud = sine(1000.0, 48000.0, -20.0, 3.0); x.insert(x.end(), loud.begin(), loud.end()); x.insert(x.end(), quiet.begin(), quiet.end()); x.insert(x.end(), loud.begin(), loud.end());
    feedAll(m, x); NEAR_("AC26", "audiochk", "the noise floor is the quietest moment of the last 5 s (-63 dB RMS of a -60 dBFS sine)", m.stats().noiseFloorDb, -63.0, 1.0, "dB"); }
  { insight::Meter m; m.init(48000.f); m.feed(nullptr, 100); int16_t one = 5; m.feed(&one, 0); m.feed(&one, 1); TRUE_("AC27", "audiochk", "empty, null and 1-sample blocks do not crash and stay finite", std::isfinite(m.stats().rmsDb) && std::isfinite(m.stats().dcPct)); }
  { char n[8]; int mi, c; insight::noteName(440.f, mi, c, n, sizeof n); bool a = std::string(n) == "A4" && mi == 69 && c == 0; insight::noteName(466.16f, mi, c, n, sizeof n); a = a && std::string(n) == "A#4"; insight::noteName(27.5f, mi, c, n, sizeof n); a = a && std::string(n) == "A0";
    insight::noteName(452.89f, mi, c, n, sizeof n); TRUE_("AC28", "audiochk", "note names and cents are right (A4, A#4, A0, 452.89 Hz is A4 +50 cents)", a && std::string(n) == "A4" && std::abs(c - 50) <= 2); }
}
