// Tests for include/zerog/summerrender.h (RN1-RN14).
#include <cmath>
#include <memory>
#include <string>
#include <vector>
#include "harness.h"
#include "zerog/summerrender.h"
#include "zerog/wav.h"
using namespace zerog;
static const double kPiR = 3.14159265358979323846;
static uint32_t gsr = 77777u;
static float rndR() { gsr ^= gsr << 13; gsr ^= gsr >> 17; gsr ^= gsr << 5; return float(gsr >> 8) * (1.0f / 16777216.0f) * 2.f - 1.f; }

namespace {
std::vector<float> sineStereo(size_t frames, double hz, double dbfs, double sr, double detune = 0.0) {
  std::vector<float> v(frames * 2); const double a = std::pow(10.0, dbfs / 20.0); for (size_t i = 0; i < frames; ++i) { const double t = double(i) / sr; v[2 * i] = float(a * std::sin(2 * kPiR * hz * t)); v[2 * i + 1] = float(a * std::sin(2 * kPiR * (hz + detune) * t + 0.3)); } return v;
}
std::vector<float> noiseStereo(size_t frames, double amp) { std::vector<float> v(frames * 2); for (auto& x : v) x = float(amp) * rndR(); return v; }
struct Out { bool ok = false; uint32_t rate = 0; uint64_t frames = 0; std::vector<float> st; };
Out decodeWav(const std::vector<uint8_t>& d) {
  Out o; wav::Info in = wav::parse(d.data(), d.size() < 4096 ? d.size() : 4096, d.size()); if (!in.ok) return o;
  o.rate = in.sampleRate; o.frames = in.frames; o.st.assign(size_t(in.frames) * 2, 0.f); wav::decode(in, d.data() + in.dataOffset, size_t(in.frames), o.st.data()); o.ok = true; return o;
}
double lufsOf(const std::vector<float>& st, uint32_t rate) { loud::Meter m; m.prepare(double(rate)); std::vector<float> l(st.size() / 2), r(st.size() / 2); for (size_t i = 0; i < l.size(); ++i) { l[i] = st[2 * i]; r[i] = st[2 * i + 1]; } m.feed(l.data(), r.data(), l.size()); m.flush(); return m.integrated(); }
// runs a render to the end; returns the final state
render::State runAll(render::Renderer& r) { int guard = 0; while (r.step() && ++guard < 100000) {} return r.state(); }
struct Case { std::vector<std::unique_ptr<render::Source>> own; std::vector<render::Source*> srcs; std::vector<chain::StemSettings> ss; chain::Settings s; render::Options o; render::MemorySink out, nul;
  void add(std::vector<float> v, uint32_t rate, int ch, size_t chunk = 0, const char* name = "") { own.emplace_back(new render::MemorySource(std::move(v), rate, ch, chunk, name)); srcs.push_back(own.back().get()); ss.emplace_back(); } };
}  // namespace

void run_summer_render() {
  // RN1 reaches the target loudness unless the ceiling prevents it, then says so
  {
    Case c; c.add(sineStereo(48000 * 6, 220, -24, 48000, 0.7), 48000, 2, 0, "pad"); c.add(noiseStereo(48000 * 6, 0.05), 48000, 2, 0, "noise"); c.add(sineStereo(44100 * 6, 1000, -26, 44100, 3.0), 44100, 2, 0, "lead44");
    c.s.targetLufs = -16.0; c.s.format = chain::OutFmt::Float32; render::Renderer r; const bool ok = r.begin(c.srcs, c.ss, c.s, &c.out, nullptr, c.o); const render::State st = runAll(r);
    const Out o = decodeWav(c.out.data); const double l = o.ok ? lufsOf(o.st, o.rate) : 0.0;
    TRUE_("RN1a", "summer_render", "a three-stem render (48k, 48k, 44.1k) finishes and commits", ok && st == render::State::Done && c.out.committed);
    MAX_("RN1b", "summer_render", "the output reaches the -16 LUFS target within 0.5 LU", std::fabs(l + 16.0), 0.5, "LU");
    Case h; h.add(sineStereo(48000 * 6, 1000, -20, 48000), 48000, 2); h.s.targetLufs = 0.0; h.s.ceilingDb = -1.f; h.s.format = chain::OutFmt::Float32; render::Renderer r2; r2.begin(h.srcs, h.ss, h.s, &h.out, nullptr, h.o); runAll(r2); const Out o2 = decodeWav(h.out.data);
    TRUE_("RN1c", "summer_render", "an unreachable target (0 LUFS for a full-scale sine under a -1 dBFS ceiling) is reported as held below the target", r2.report().find("held the result") != std::string::npos && lufsOf(o2.st, o2.rate) < -0.5);
    double pk = 0; for (float x : o2.st) pk = std::max(pk, double(std::fabs(x))); MAX_("RN1d", "summer_render", "even then the sample peak stays at or below the ceiling", 20 * std::log10(pk), -1.0 + 1e-4, "dBFS");
  }
  // RN2 cancel before commit aborts and commits nothing
  {
    Case c; c.add(noiseStereo(48000 * 4, 0.1), 48000, 2); render::Renderer r; r.begin(c.srcs, c.ss, c.s, &c.out, &c.nul, c.o); for (int i = 0; i < 3; ++i) r.step(); r.cancel(); const bool more = r.step();
    TRUE_("RN2", "summer_render", "cancel mid-render aborts both sinks, commits neither, and step() stops", !more && c.out.aborted && !c.out.committed && c.nul.aborted && !c.nul.committed && r.state() == render::State::Cancelled && c.out.data.empty());
  }
  // RN3 a failing sink (disk full) aborts cleanly
  {
    Case c; c.add(noiseStereo(48000 * 4, 0.1), 48000, 2); c.out.failAfter = 3; render::Renderer r; r.begin(c.srcs, c.ss, c.s, &c.out, nullptr, c.o); const render::State st = runAll(r);
    TRUE_("RN3a", "summer_render", "a sink that fails on its 4th write ends in Failed with the output aborted and nothing committed", st == render::State::Failed && c.out.aborted && !c.out.committed && !r.error().empty());
    Case d; d.add(noiseStereo(4800, 0.1), 48000, 2); d.out.failAfter = 0; render::Renderer q; q.begin(d.srcs, d.ss, d.s, &d.out, nullptr, d.o); const render::State s3 = runAll(q);
    TRUE_("RN3b", "summer_render", "a sink that refuses even the header ends in Failed with the output aborted (the header is written at the start of the write pass)", s3 == render::State::Failed && d.out.aborted && !d.out.committed);
  }
  // RN4 output length is the longest stem (with delays), in the WAV header and in the data
  {
    Case c; c.add(noiseStereo(1000, 0.1), 48000, 2); c.add(noiseStereo(7000, 0.1), 48000, 2); c.add(noiseStereo(4410, 0.1), 44100, 2); c.ss[0].delaySamples = 300; c.s.format = chain::OutFmt::Pcm24; c.s.targetLufs = -20;
    render::Renderer r; r.begin(c.srcs, c.ss, c.s, &c.out, nullptr, c.o); runAll(r); const Out o = decodeWav(c.out.data);
    TRUE_("RN4a", "summer_render", "a 1000, 7000 and 4410 (44.1k = 4800) frame project is 7000 frames long, header and data", o.ok && o.frames == 7000 && c.out.data.size() == 44 + 7000 * 2 * 3);
    Case d; d.add(noiseStereo(2000, 0.1), 48000, 2); d.ss[0].delaySamples = 1500; render::Renderer q; q.begin(d.srcs, d.ss, d.s, &d.out, nullptr, d.o); runAll(q);
    TRUE_("RN4b", "summer_render", "a stem delayed by 1500 samples makes the project 3500 frames long", q.frames() == 3500);
    Case e; e.add(noiseStereo(2000, 0.1), 48000, 2); e.ss[0].delaySamples = -500; render::Renderer q2; q2.begin(e.srcs, e.ss, e.s, &e.out, nullptr, e.o); runAll(q2);
    TRUE_("RN4c", "summer_render", "a stem advanced by 500 samples makes the project 1500 frames long", q2.frames() == 1500);
  }
  // RN5 the report lists stages and numbers
  {
    Case c; c.add(sineStereo(48000 * 2, 440, -20, 48000), 48000, 2, 0, "bassline"); c.add(sineStereo(48000 * 2, 880, -20, 48000), 48000, 1, 0, "mono lead"); c.s.busMode = bus::Mode::Voltage; c.s.compOn = true; c.s.eqOn = true; c.s.targetLufs = -18;
    c.ss[0].flavour = stage::Flavour::Tube; c.ss[0].clipGainDb = 6.f; render::Renderer r; r.begin(c.srcs, c.ss, c.s, &c.out, nullptr, c.o); runAll(r); const std::string& t = r.report();
    const char* need[] = {"bassline", "mono lead", "Tube/Subtle +6.0 dB", "Passive voltage sum", "Passive EQ: on", "bus compressor: on", "Loudness before the limiter", "gain applied", "true peak", "integrated", "mono"};
    bool all = true; std::string missing; for (const char* k : need) if (t.find(k) == std::string::npos) { all = false; missing += k; missing += "; "; }
    TRUE_("RN5", "summer_render", "the report names every stem, stage setting, and the measured loudness, peak and gain", all);
    if (!all) INFO_("RN5x", "summer_render", ("missing in report: " + missing).c_str(), 0, "");
  }
  // RN6 identical settings give byte-identical output
  {
    auto build = [](Case& c) { c.add(sineStereo(48000 * 3, 300, -20, 48000, 1.1), 48000, 2); c.add(noiseStereo(44100 * 3, 0.08), 44100, 2); c.s.iron = c.s.tube = c.s.eqOn = c.s.voicingOn = c.s.compOn = c.s.tapeOn = c.s.dynOn = true; c.s.busMode = bus::Mode::Voltage; c.s.eq.a.lowBoost = 3; c.s.format = chain::OutFmt::Pcm16; c.s.dither = true; c.ss[1].delaySamples = 40; };
    Case a, b; gsr = 11; build(a); gsr = 11; build(b); render::Renderer ra, rb; ra.begin(a.srcs, a.ss, a.s, &a.out, nullptr, a.o); rb.begin(b.srcs, b.ss, b.s, &b.out, nullptr, b.o); runAll(ra); runAll(rb);
    TRUE_("RN6", "summer_render", "two renders with identical settings (all stages on, 16-bit dithered) are byte-identical", ra.done() && rb.done() && a.out.data == b.out.data && a.out.data.size() > 44);
    Case c; gsr = 11; build(c); c.s.tapeAmount = 0.9f; render::Renderer rc; rc.begin(c.srcs, c.ss, c.s, &c.out, nullptr, c.o); runAll(rc); TRUE_("RN6b", "summer_render", "changing a setting changes the output", c.out.data != a.out.data);
  }
  // RN7 all-zero project: renders, no gain change, reports silence, output all zero
  {
    Case c; c.add(std::vector<float>(48000 * 2, 0.f), 48000, 2); c.add(std::vector<float>(48000, 0.f), 48000, 1); c.s.iron = c.s.compOn = true; c.s.format = chain::OutFmt::Pcm16; render::Renderer r; r.begin(c.srcs, c.ss, c.s, &c.out, nullptr, c.o); runAll(r); const Out o = decodeWav(c.out.data);
    bool zero = o.ok; for (float x : o.st) zero = zero && x == 0.f;
    TRUE_("RN7a", "summer_render", "an all-zero project renders to all-zero samples", r.done() && zero && o.frames == 48000);
    TRUE_("RN7b", "summer_render", "silence: gain 0 dB applied and the report says the project is silent", r.gainAppliedDb() == 0.0 && r.report().find("silent") != std::string::npos);
  }
  // RN8 equal-loudness A/B: compareGainDb matches the processed output to the Reference sum
  {
    Case c; c.add(sineStereo(48000 * 5, 200, -22, 48000, 0.5), 48000, 2); c.add(noiseStereo(48000 * 5, 0.06), 48000, 2); c.s.format = chain::OutFmt::Float32; c.s.compOn = true; c.s.compAmount = 0.8f; c.s.tapeOn = true; c.s.tapeAmount = 0.8f; c.s.limiterOn = true; c.o.measureReference = true;
    for (auto& x : c.ss) { x.depth = stage::Depth::Strong; x.clipGainDb = 8.f; }
    render::Renderer r; r.begin(c.srcs, c.ss, c.s, &c.out, nullptr, c.o); runAll(r); const Out proc = decodeWav(c.out.data);
    Case d; d.add(sineStereo(48000 * 5, 200, -22, 48000, 0.5), 48000, 2); d.add(noiseStereo(1, 0.0), 48000, 2); d.srcs.pop_back(); d.own.pop_back(); d.ss.pop_back();
    // rebuild the same noise: use the first case's stems directly
    Case e; for (auto& s : c.own) { (void)s; } e.s = c.s; e.s.reference = true; e.s.format = chain::OutFmt::Float32; e.o.applyTarget = false;
    c.own[0]->rewind(); c.own[1]->rewind(); e.srcs = c.srcs; e.ss = c.ss; render::Renderer rr; rr.begin(e.srcs, e.ss, e.s, &e.out, nullptr, e.o); runAll(rr); const Out ref = decodeWav(e.out.data);
    const double g = r.compareGainDb(); std::vector<float> m = proc.st; const float k = float(std::pow(10.0, g / 20.0)); for (float& x : m) x *= k;
    TRUE_("RN8a", "summer_render", "compareGainDb is available after a render with measureReference", r.compareAvailable());
    MAX_("RN8b", "summer_render", "after the matching gain the processed and Reference outputs differ by under 0.1 LU", std::fabs(lufsOf(m, proc.rate) - lufsOf(ref.st, ref.rate)), 0.1, "LU");
    INFO_("RN8c", "summer_render", "matching gain (processed to Reference)", g, "dB");
  }
  // RN9 null file: with Amount 0 and no target gain, Reference minus processed is zero
  {
    Case c; c.add(sineStereo(48000 * 3, 330, -20, 48000, 1.0), 48000, 2); c.add(noiseStereo(48000 * 3, 0.1), 48000, 2); c.s.amount = 0.f; c.s.limiterOn = false; c.s.iron = c.s.compOn = c.s.eqOn = true; c.s.format = chain::OutFmt::Float32; c.o.applyTarget = false;
    for (auto& x : c.ss) { x.depth = stage::Depth::Strong; x.clipGainDb = 10.f; }
    render::Renderer r; r.begin(c.srcs, c.ss, c.s, &c.out, &c.nul, c.o); const render::State st = runAll(r); const Out n = decodeWav(c.nul.data); double mx = 0; for (float x : n.st) mx = std::max(mx, double(std::fabs(x)));
    TRUE_("RN9a", "summer_render", "a null file is written and committed", st == render::State::Done && c.nul.committed && n.ok && n.frames == r.frames());
    MAX_("RN9b", "summer_render", "with Amount 0 and no target gain the null file is silent (below -120 dBFS)", mx, 1e-6, "");
    Case d; d.add(sineStereo(48000 * 3, 330, -20, 48000, 1.0), 48000, 2); d.s.limiterOn = false; d.s.format = chain::OutFmt::Float32; d.o.applyTarget = false; d.ss[0].depth = stage::Depth::Strong; d.ss[0].clipGainDb = 10.f;
    render::Renderer q; q.begin(d.srcs, d.ss, d.s, &d.out, &d.nul, d.o); runAll(q); const Out n2 = decodeWav(d.nul.data); double e2 = 0; for (float x : n2.st) e2 += double(x) * x;
    TRUE_("RN9c", "summer_render", "with the clip stage doing its work (Amount 1) the null file is not silent", e2 > 1e-6);
  }
  // RN10 settings save / load round trip, then an identical render
  {
    chain::Settings s; std::vector<chain::StemSettings> st(3); s.amount = 0.65f; s.busMode = bus::Mode::VirtualEarth; s.busParams.sourceZ = 2; s.busParams.seed = 99; s.busParams.extraZ[1] = 120.f; s.eqOn = true; s.eq.a.lowBoost = 7; s.eq.b.hpf = 3; s.eq.midSide = true; s.eq.makeup = eq::Makeup::Tube;
    s.voicingOn = true; s.voicing.lowDb = -1.5f; s.compOn = true; s.compCharacter = 2; s.widthOn = true; s.width = 1.4f; s.targetLufs = -9.5; s.calLevelDbfs = -14.25; s.format = chain::OutFmt::Pcm24; s.dither = false;
    st[0].flavour = stage::Flavour::Tube; st[0].clipGainDb = -7.5f; st[1].pan = 0.35f; st[1].polarity = true; st[2].delaySamples = -77; st[2].monoBelowHz = 120.f;
    const std::string t = render::saveSettings(s, st); chain::Settings s2; std::vector<chain::StemSettings> st2; const bool ok = render::loadSettings(t, s2, st2); const std::string t2 = render::saveSettings(s2, st2);
    TRUE_("RN10a", "summer_render", "saveSettings then loadSettings then saveSettings reproduces the text exactly", ok && t == t2 && st2.size() == 3);
    TRUE_("RN10b", "summer_render", "loaded values match (spot checks: bus, eq, stem delay, enum, double)", s2.busMode == bus::Mode::VirtualEarth && s2.busParams.seed == 99 && s2.eq.a.lowBoost == 7 && s2.eq.makeup == eq::Makeup::Tube && st2[2].delaySamples == -77 && st2[0].flavour == stage::Flavour::Tube && s2.calLevelDbfs == -14.25 && st2[1].polarity);
    chain::Settings keep; std::vector<chain::StemSettings> keepSt(1); std::string bad = t; const size_t p = bad.find("amount="); bad.replace(p, 12, "amount=oops\n");
    const bool r1 = render::loadSettings(bad, keep, keepSt); const bool r2 = render::loadSettings("not a settings file", keep, keepSt); const bool r3 = render::loadSettings(t + "futureKey=1\n", keep, keepSt);
    TRUE_("RN10c", "summer_render", "malformed text is refused and leaves the objects untouched; an unknown key is ignored", !r1 && !r2 && r3 && keep.amount == s.amount);
    const bool rng = !render::loadSettings("zerog-summer-settings 1\nstems=2\namount=nan\n", keep, keepSt) && !render::loadSettings("zerog-summer-settings 1\nstems=2\nbusMode=9\n", keep, keepSt) && !render::loadSettings("zerog-summer-settings 1\namount=0.5\n", keep, keepSt);
    TRUE_("RN10d", "summer_render", "NaN, an out-of-range enum and a file without a stem count are refused", rng);
    auto build = [&](Case& c, const chain::Settings& cs, const std::vector<chain::StemSettings>& sts) { c.add(sineStereo(48000 * 2, 250, -20, 48000), 48000, 2); c.add(noiseStereo(48000 * 2, 0.1), 48000, 2); c.add(noiseStereo(48000 * 2, 0.05), 48000, 1); c.s = cs; c.ss = sts; };
    Case a, b; gsr = 21; build(a, s, st); gsr = 21; build(b, s2, st2); render::Renderer ra, rb; ra.begin(a.srcs, a.ss, a.s, &a.out, nullptr, a.o); rb.begin(b.srcs, b.ss, b.s, &b.out, nullptr, b.o); runAll(ra); runAll(rb);
    TRUE_("RN10e", "summer_render", "rendering with the reloaded settings is byte-identical to the first render", ra.done() && rb.done() && a.out.data == b.out.data);
  }
  // RN11 sources that return short reads give the same result as ones that return big reads
  {
    auto build = [](Case& c, size_t chunk) { c.add(sineStereo(44100 * 2, 500, -20, 44100, 0.4), 44100, 2, chunk); c.add(noiseStereo(48000 * 2, 0.1), 48000, 2, chunk); c.s.format = chain::OutFmt::Float32; };
    Case a, b; gsr = 5; build(a, 0); gsr = 5; build(b, 37); a.s.limiterOn = b.s.limiterOn = false; render::Renderer ra, rb; ra.begin(a.srcs, a.ss, a.s, &a.out, nullptr, a.o); rb.begin(b.srcs, b.ss, b.s, &b.out, nullptr, b.o); runAll(ra); runAll(rb);
    TRUE_("RN11", "summer_render", "37-frame short reads from the sources give the same bytes as full reads", ra.done() && rb.done() && a.out.data == b.out.data);
  }
  // RN12 invalid input is refused without side effects
  {
    render::MemorySink out; render::Renderer r; Case c; const bool a = r.begin(c.srcs, c.ss, c.s, &out, nullptr, c.o); Case d; d.add(std::vector<float>(), 48000, 2); const bool b = r.begin(d.srcs, d.ss, d.s, &out, nullptr, d.o);
    Case e; for (int i = 0; i < 9; ++i) e.add(noiseStereo(100, 0.1), 48000, 2); const bool f = r.begin(e.srcs, e.ss, e.s, &out, nullptr, e.o); Case g; g.add(noiseStereo(100, 0.1), 0, 2); const bool h = r.begin(g.srcs, g.ss, g.s, &out, nullptr, g.o);
    TRUE_("RN12", "summer_render", "no stems, an empty stem, 9 stems, and rate 0 are all refused", !a && !b && !f && !h && !out.committed);
  }
  // RN13 project-rate choice and a 96 kHz project
  {
    TRUE_("RN13a", "summer_render", "chooseProjectRate picks the highest stem rate, at least 48 kHz", render::chooseProjectRate({44100, 96000, 48000}) == 96000 && render::chooseProjectRate({44100}) == 48000 && render::chooseProjectRate({}) == 48000);
    Case c; c.add(sineStereo(48000, 1000, -20, 48000), 48000, 2); c.add(sineStereo(96000, 1000, -20, 96000), 96000, 2); c.o.projectRate = 96000; c.s.format = chain::OutFmt::Float32; c.s.targetLufs = -23; render::Renderer r; r.begin(c.srcs, c.ss, c.s, &c.out, nullptr, c.o); runAll(r); const Out o = decodeWav(c.out.data);
    TRUE_("RN13b", "summer_render", "a 96 kHz project is written at 96 kHz with 96000 frames", r.done() && o.rate == 96000 && o.frames == 96000);
  }
  // RN14 progress rises monotonically to 1
  {
    Case c; c.add(noiseStereo(48000 * 3, 0.1), 48000, 2); c.o.measureReference = true; render::Renderer r; r.begin(c.srcs, c.ss, c.s, &c.out, nullptr, c.o); float last = -1; bool mono = true; int steps = 0; while (r.step()) { const float p = r.progress(); mono = mono && p >= last - 1e-6f; last = p; ++steps; }
    TRUE_("RN14", "summer_render", "progress never goes backwards and ends at 1.0 after the last step", mono && r.progress() == 1.f && steps > 3);
  }
}
