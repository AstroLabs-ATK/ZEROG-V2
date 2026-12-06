// Tests for include/zerog/playq.h
#include <atomic>
#include <chrono>
#include <set>
#include <thread>
#include <vector>
#include "harness.h"
#include "zerog/playq.h"
using namespace zerog::play;

static void fill(Ring& r, int16_t v, size_t frames) { std::vector<int16_t> b(frames * 2, v); size_t done = 0; while (done < frames) done += r.write(b.data(), frames - done); }

void run_playq() {
  { Ring r; r.init(4096); const size_t N = 300000; std::atomic<bool> ok{true}; std::atomic<size_t> got{0};
    std::thread prod([&] { uint32_t rng = 9; std::vector<int16_t> b(512 * 2); size_t sent = 0; while (sent < N) { rng = rng * 1664525u + 1013904223u; const size_t n = std::min<size_t>(N - sent, 1 + (rng >> 20) % 500);
        for (size_t i = 0; i < n; ++i) { const uint16_t v = uint16_t(sent + i); b[2 * i] = int16_t(v); b[2 * i + 1] = int16_t(~v); }
        size_t w = 0; while (w < n) { const size_t k = r.write(b.data() + w * 2, n - w); w += k; if (!k) std::this_thread::yield(); } sent += n; if ((rng >> 28) == 0) std::this_thread::sleep_for(std::chrono::microseconds(200)); } });
    std::vector<int16_t> o(256 * 2); size_t seen = 0; auto t0 = std::chrono::steady_clock::now();
    while (seen < N && std::chrono::steady_clock::now() - t0 < std::chrono::seconds(20)) { const size_t n = r.read(o.data(), 256); for (size_t i = 0; i < n; ++i) { const uint16_t v = uint16_t(seen + i); if (o[2 * i] != int16_t(v) || o[2 * i + 1] != int16_t(~v)) ok = false; } seen += n; if (!n) std::this_thread::yield(); }
    prod.join(); got = seen; TRUE_("P1a", "playq", "a producer thread that stalls at random delivers 300000 frames in order with no loss", ok && got == N); }
  { Ring r; r.init(1024); Transport t; t.attach(&r); t.play(); std::vector<int16_t> o(256 * 2, 7); t.render(o.data(), 256); bool zero = true; for (int16_t v : o) zero = zero && v == 0;
    TRUE_("P2a", "playq", "an empty ring plays silence and counts every missing frame as an underrun", zero && t.underruns() == 256 && t.framesPlayed() == 0); }
  { Ring r; r.init(8192); Transport t; t.attach(&r); fill(r, 20000, 4000); t.play(); std::vector<int16_t> o(256 * 2); std::vector<int16_t> all; for (int i = 0; i < 3; ++i) { t.render(o.data(), 256); all.insert(all.end(), o.begin(), o.end()); }
    const bool up = std::abs(all[0]) < 100 && std::abs(all[2 * 120]) > 9000 && std::abs(all[2 * 120]) < 11000 && all[2 * 300] == 20000;
    t.pause(); std::vector<int16_t> down; int blocks = 0; while (!t.silent() && blocks < 10) { t.render(o.data(), 64); down.insert(down.end(), o.begin(), o.begin() + 64 * 2); ++blocks; }
    int maxStep = 0; for (size_t i = 1; i < down.size() / 2; ++i) maxStep = std::max(maxStep, std::abs(int(down[2 * i]) - int(down[2 * (i - 1)])));
    const size_t left = r.readable(); t.render(o.data(), 256); bool still = true; for (int16_t v : o) still = still && v == 0; const size_t after = r.readable();
    TRUE_("P2b", "playq", "play fades in over 240 frames to full level, with no click", up);
    TRUE_("P2c", "playq", "pause fades to silence within 240 frames, steps no bigger than one fade step, and stops consuming audio", t.silent() && int(down.size() / 2) <= 256 && maxStep <= 20000 / 240 + 2 && still && left == after); }
  { std::vector<int16_t> o(256 * 2);
    Ring r2; r2.init(8192); Transport t2; t2.attach(&r2); t2.play(); fill(r2, 1, 600); for (int i = 0; i < 3; ++i) t2.render(o.data(), 256);   // full gain, ring now empty
    r2.clear(); const uint64_t p0 = t2.framesPlayed(); t2.pushBoundary(p0, 0); fill(r2, 10000, 1000); t2.pushBoundary(p0 + 1000, 1); fill(r2, -10000, 1500);
    std::vector<int16_t> out; int cur750 = -9, cur1000 = -9; for (int i = 0; i < 10; ++i) { std::vector<int16_t> b(250 * 2); t2.render(b.data(), 250); out.insert(out.end(), b.begin(), b.end()); if (i == 2) cur750 = t2.currentTrack(); if (i == 3) cur1000 = t2.currentTrack(); }
    bool noGap = true, exact = true; for (int i = 0; i < 2500; ++i) { if (out[size_t(2 * i)] == 0) noGap = false; const int16_t want = i < 1000 ? 10000 : -10000; if (out[size_t(2 * i)] != want) exact = false; }
    TRUE_("P3a", "playq", "gapless: two tracks written back to back come out with no inserted silence and in order", noGap && exact);
    TRUE_("P3b", "playq", "the transport reports the new track as soon as the old one has played out (750 frames in: track 0; 1000 in: track 1)", cur750 == 0 && cur1000 == 1 && t2.currentTrack() == 1);
    t2.pause(); int blocks = 0; std::vector<int16_t> b(256 * 2); while (!t2.silent() && blocks < 10) { t2.render(b.data(), 256); ++blocks; } t2.flush(); TRUE_("P3c", "playq", "flush() after a pause drops queued audio so a seek starts clean", t2.silent() && r2.readable() == 0); }
  { Queue q; q.set(5, 2); const int c0 = q.current(); const int n1 = q.next(), n2 = q.next(), n3 = q.next(), n4 = q.next(); const int p1 = q.prev();
    TRUE_("P4a", "playq", "repeat off: sequential order from the start index, -1 at the end", c0 == 2 && n1 == 3 && n2 == 4 && n3 == -1 && n4 == -1 && p1 == 3); }
  { Queue q; q.set(3, 0); q.setRepeat(RepeatAll); std::vector<int> v; for (int i = 0; i < 6; ++i) v.push_back(q.next()); const int pw = q.prev();
    Queue o; o.set(3, 1); o.setRepeat(RepeatOne); const int a = o.next(), b = o.next(); Queue s; s.set(3, 0); const int ps = s.prev();
    TRUE_("P4b", "playq", "repeat all wraps, repeat one stays, prev at the start restarts it", v == std::vector<int>({1, 2, 0, 1, 2, 0}) && pw >= 0 && a == 1 && b == 1 && ps == 0); }
  { Queue q; q.set(20, 7); q.setShuffle(true, 99); q.setRepeat(RepeatAll); std::vector<int> cyc1{q.current()}; for (int i = 0; i < 19; ++i) cyc1.push_back(q.next()); std::vector<int> cyc2; for (int i = 0; i < 20; ++i) cyc2.push_back(q.next());
    std::set<int> s1(cyc1.begin(), cyc1.end()), s2(cyc2.begin(), cyc2.end()); TRUE_("P4c", "playq", "shuffle plays every item exactly once per cycle, keeps the chosen item first, and never repeats across the cycle boundary", cyc1[0] == 7 && s1.size() == 20 && s2.size() == 20 && cyc1.back() != cyc2.front()); }
  { Queue q; q.set(0, 0); const bool e = q.current() == -1 && q.next() == -1 && q.prev() == -1; q.set(-4, 9); Queue o; o.set(3, 99); TRUE_("P4d", "playq", "empty and out-of-range queues are safe", e && q.current() == -1 && o.current() == 2); }
}
