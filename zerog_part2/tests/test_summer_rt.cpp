// Tests for the realtime-safe EQ path (RT1-RT5): PassiveEq::build()/install() and eq::AsyncEq.
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <new>
#include <random>
#include <thread>
#include <vector>
#include "harness.h"
#include "zerog/eqasync.h"
#include "zerog/summerchain.h"
using namespace zerog;
namespace ch = zerog::chain;

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
namespace {
std::atomic<long> gAllocs{0}; thread_local bool gTrack = false;
}
void* operator new(size_t n) { if (gTrack) gAllocs.fetch_add(1); void* p = std::malloc(n ? n : 1); if (!p) throw std::bad_alloc(); return p; }
void* operator new[](size_t n) { if (gTrack) gAllocs.fetch_add(1); void* p = std::malloc(n ? n : 1); if (!p) throw std::bad_alloc(); return p; }
void* operator new(size_t n, const std::nothrow_t&) noexcept { if (gTrack) gAllocs.fetch_add(1); return std::malloc(n ? n : 1); }
void* operator new[](size_t n, const std::nothrow_t&) noexcept { if (gTrack) gAllocs.fetch_add(1); return std::malloc(n ? n : 1); }
void operator delete(void* p) noexcept { if (gTrack) gAllocs.fetch_add(1); std::free(p); }
void operator delete[](void* p) noexcept { if (gTrack) gAllocs.fetch_add(1); std::free(p); }
void operator delete(void* p, size_t) noexcept { if (gTrack) gAllocs.fetch_add(1); std::free(p); }
void operator delete[](void* p, size_t) noexcept { if (gTrack) gAllocs.fetch_add(1); std::free(p); }

#pragma GCC diagnostic pop
namespace {
eq::Settings mk(int variant) {
  eq::Settings s; eq::Set& a = s.a;
  switch (variant) {
    case 1: a.lowBoost = 6; a.lowAtten = 4; a.hiBoost = 5; a.hpf = 2; break;
    case 2: a.aBoost = 5; a.aFreq = 6; a.bCut = 4; a.bFreq = 5; a.lpf = 3; break;
    case 3: a.lowBoost = 3; a.bBoost = 7; a.bFreq = 8; a.hiAtten = 3; s.midSide = true; s.b.hiBoost = 6; s.b.hpf = 3; break;
    case 4: a.hiBoost = 8; a.hiBoostCorner = 4; s.makeup = eq::Makeup::Tube; break;
    default: break;
  }
  return s;
}
double respDb(const eq::PassiveEq& e, double f) { return 20.0 * std::log10(std::abs(e.response(f, 0))); }
}  // namespace

void run_summer_rt() {
  const double sr = 48000.0; std::mt19937 rng(5); std::normal_distribution<float> nd(0.f, 0.1f);
  // RT1/RT2/RT4: build()+install() == set(), bit for bit, and install()/process() allocate nothing
  {
    eq::PassiveEq A, B; A.prepare(sr); B.prepare(sr); eq::PassiveEq::Plan plan; std::vector<float> al(64), ar(64), bl(64), br(64);
    bool same = true; long allocs = 0; int changedBuilds = -1;
    for (int blk = 0; blk < 5 * 40; ++blk) {
      for (int i = 0; i < 64; ++i) { al[size_t(i)] = bl[size_t(i)] = nd(rng); ar[size_t(i)] = br[size_t(i)] = nd(rng); }
      if (blk % 40 == 0) {
        const eq::Settings s = mk(blk / 40); A.set(s); B.build(s, plan);
        const int before = B.builds(); gTrack = true; const long a0 = gAllocs.load(); B.install(plan); allocs += gAllocs.load() - a0; gTrack = false;
        if (blk / 40 == 1) changedBuilds = B.builds() - before;
      }
      A.process(al.data(), ar.data(), 64);
      gTrack = true; const long a0 = gAllocs.load(); B.process(bl.data(), br.data(), 64); allocs += gAllocs.load() - a0; gTrack = false;
      for (int i = 0; i < 64; ++i) same = same && al[size_t(i)] == bl[size_t(i)] && ar[size_t(i)] == br[size_t(i)];
    }
    TRUE_("RT1", "summer_rt", "build()+install() gives exactly the same samples as set() across five setting changes (incl. mid/side and tube make-up)", same);
    TRUE_("RT2", "summer_rt", "install() and process() make no heap allocation or free", allocs == 0);
    INFO_("RT2n", "summer_rt", "heap operations counted on the audio side", double(allocs), "");
    TRUE_("RT4", "summer_rt", "a change touching three sections (two bells and the low-pass) replaces only those, 3 sections x 2 channels (not all 12)", changedBuilds == 6);
    INFO_("RT4n", "summer_rt", "sections replaced by the second change", double(changedBuilds), "");
  }
  // RT3: threaded, flat to settings 1 with the worker; the audio thread allocates nothing; the final response matches a synchronous build
  {
    eq::AsyncEq E; E.prepare(sr, mk(0)); std::vector<float> l(64), r(64); long allocs = 0;
    const eq::Settings want = mk(1);
    for (int blk = 0; blk < 1500; ++blk) {
      for (int i = 0; i < 64; ++i) { l[size_t(i)] = nd(rng); r[size_t(i)] = nd(rng); }
      if (blk == 100) E.request(want);
      gTrack = true; const long a0 = gAllocs.load(); E.process(l.data(), r.data(), 64); allocs += gAllocs.load() - a0; gTrack = false;
      std::this_thread::sleep_for(std::chrono::microseconds(300));
    }
    eq::PassiveEq ref; ref.prepare(sr); ref.setNow(want); double worst = 0; for (double f : {30.0, 80.0, 250.0, 1000.0, 4000.0, 9000.0}) worst = std::max(worst, std::fabs(respDb(E.eq(), f) - respDb(ref, f)));
    TRUE_("RT3a", "summer_rt", "the worker's design was installed after request()", E.installs() >= 1);
    MAX_("RT3b", "summer_rt", "response after the async install equals a synchronous build (max difference over 6 frequencies)", worst, 1e-9, "dB");
    TRUE_("RT3c", "summer_rt", "the audio thread allocated nothing while the worker designed and installed", allocs == 0);
  }
  // RT5: a flood of requests settles on the last one and never blocks
  {
    eq::AsyncEq E; E.prepare(sr, mk(0)); std::vector<float> l(64), r(64); eq::Settings last;
    for (int blk = 0; blk < 2500; ++blk) {
      for (int i = 0; i < 64; ++i) { l[size_t(i)] = nd(rng); r[size_t(i)] = nd(rng); }
      if (blk < 400 && blk % 2 == 0) { last = mk(1 + (blk / 2) % 4); last.a.lowBoost = (blk / 2) % 11; E.request(last); }
      E.process(l.data(), r.data(), 64); std::this_thread::sleep_for(std::chrono::microseconds(300));
    }
    eq::PassiveEq ref; ref.prepare(sr); ref.setNow(last); double worst = 0; for (double f : {40.0, 120.0, 700.0, 2500.0, 7000.0}) worst = std::max(worst, std::fabs(respDb(E.eq(), f) - respDb(ref, f)));
    MAX_("RT5", "summer_rt", "after 200 rapid requests the EQ ends on the last one (max response difference over 5 frequencies)", worst, 1e-9, "dB");
    INFO_("RT5n", "summer_rt", "installs done for 200 requests", double(E.installs()), "");
  }
  // RT6: the live (non-offline) chain takes its EQ through the worker and the audio side allocates nothing
  {
    auto level = [&](bool eqOn, long* allocsOut) {
      ch::Chain c; c.prepare(48000.0, 1, false, 1); ch::Settings st; st.eqOn = eqOn; st.eq.a.lowBoost = 8; st.eq.a.lowCorner = 3; st.limiterOn = false; c.set(st);
      ch::StemSettings ss; c.setStem(0, ss);
      std::vector<float> l(256), r(256), oL(256), oR(256); double e = 0; long allocs = 0; size_t cnt = 0;
      for (int blk = 0; blk < 1200; ++blk) {
        for (int i = 0; i < 256; ++i) { l[size_t(i)] = r[size_t(i)] = 0.03f * std::sin(6.2831853f * 40.f * float(blk * 256 + i) / 48000.f); }
        const float* pl[1] = {l.data()}; const float* pr[1] = {r.data()};
        gTrack = true; const long a0 = gAllocs.load(); c.process(pl, pr, 256, oL.data(), oR.data()); allocs += gAllocs.load() - a0; gTrack = false;
        if (blk >= 1000) { for (int i = 0; i < 256; ++i) { e += double(oL[size_t(i)]) * oL[size_t(i)]; ++cnt; } }
        std::this_thread::sleep_for(std::chrono::microseconds(400));
      }
      if (allocsOut) { *allocsOut = allocs; }
      return 10.0 * std::log10(e / double(cnt) + 1e-30);
    };
    long al = 0; const double on = level(true, &al), off = level(false, nullptr);
    NEAR_("RT6a", "summer_rt", "live chain: a +8 dB low shelf (100 Hz corner) lifts a 40 Hz tone by 4.5 to 9.5 dB once the worker's design is installed", on - off, 7.0, 2.5, "dB");
    TRUE_("RT6b", "summer_rt", "live chain: no heap operations on the audio side while the EQ is requested and installed", al == 0);
  }
}
