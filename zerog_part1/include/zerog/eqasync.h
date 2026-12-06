// Realtime-safe wrapper around eq::PassiveEq: the audio thread never designs a circuit. request() (cheap, lock-free, any thread) leaves the wanted
// settings in a mailbox; a worker thread designs the sections (allocates, about 0.7 ms on a PC) and hands the finished plan to the audio thread, which
// installs it at the start of the next process() call (no allocation, no locks; the displaced sections are freed by the worker later).
// A change therefore takes effect after a few milliseconds plus the 12 ms crossfade. prepare() and the destructor are NOT realtime.
// Tests: tests/test_summer_rt.cpp. Platform-free apart from std::thread.
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>
#include "zerog/passiveeq.h"

namespace zerog {
namespace eq {

class AsyncEq {
 public:
  AsyncEq() = default;
  AsyncEq(const AsyncEq&) = delete; AsyncEq& operator=(const AsyncEq&) = delete;
  ~AsyncEq() { stop(); }

  // Not realtime. Starts flat/instant at `initial`, then (re)starts the worker.
  void prepare(double sr, const Settings& initial) {
    stop(); eq_.prepare(sr); eq_.setNow(initial); { int32_t v[kWords]; packPlain(initial, v); for (int i = 0; i < kWords; ++i) { mail_[i].store(v[i]); lastReq_[i] = v[i]; } } seq_.store(0); builtSeq_ = 0; state_.store(kFree); quit_.store(false);
    worker_ = std::thread([this] { loop(); });
  }
  // One requesting thread at a time (the audio thread, say), no allocation, no locks. The newest request wins; repeating the last request does nothing.
  void request(const Settings& s) {
    int32_t v[kWords]; packPlain(s, v); bool same = true; for (int i = 0; i < kWords; ++i) same = same && v[i] == lastReq_[i];
    if (same) return;
    for (int i = 0; i < kWords; ++i) lastReq_[i] = v[i];
    const uint32_t q = seq_.load(std::memory_order_relaxed); seq_.store(q + 1, std::memory_order_release);
    for (int i = 0; i < kWords; ++i) { mail_[i].store(v[i], std::memory_order_relaxed); }
    seq_.store(q + 2, std::memory_order_release);
  }
  void process(float* l, float* r, size_t n) {
    if (state_.load(std::memory_order_acquire) == kReady) { eq_.install(plan_); state_.store(kFree, std::memory_order_release); ++installs_; }
    eq_.process(l, r, n);
  }
  int installs() const { return installs_; }
  PassiveEq& eq() { return eq_; }
  void stop() { if (worker_.joinable()) { quit_.store(true); worker_.join(); } }

 private:
  static constexpr int kSetInts = 17, kWords = 2 * kSetInts + 2;
  static void packSet(const Set& s, int32_t* v) {
    const int32_t t[kSetInts] = {s.lowBoost, s.lowAtten, s.lowCorner, s.aFreq, s.aBw, s.aBoost, s.aCut, s.bFreq, s.bBw, s.bBoost, s.bCut, s.hiBoost, s.hiBoostCorner, s.hiAtten, s.hiAttenCorner, s.hpf, s.lpf};
    for (int i = 0; i < kSetInts; ++i) v[i] = t[i];
  }
  static void unpackSet(const int32_t* v, Set& s) {
    s.lowBoost = v[0]; s.lowAtten = v[1]; s.lowCorner = v[2]; s.aFreq = v[3]; s.aBw = v[4]; s.aBoost = v[5]; s.aCut = v[6]; s.bFreq = v[7]; s.bBw = v[8]; s.bBoost = v[9]; s.bCut = v[10];
    s.hiBoost = v[11]; s.hiBoostCorner = v[12]; s.hiAtten = v[13]; s.hiAttenCorner = v[14]; s.hpf = v[15]; s.lpf = v[16];
  }
  static void packPlain(const Settings& s, int32_t* v) { packSet(s.a, v); packSet(s.b, v + kSetInts); v[2 * kSetInts] = s.midSide ? 1 : 0; v[2 * kSetInts + 1] = int32_t(s.makeup); }
  void loop() {
    while (!quit_.load()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(3));
      if (state_.load(std::memory_order_acquire) != kFree) continue;
      const uint32_t q = seq_.load(std::memory_order_acquire); if ((q & 1u) || q == builtSeq_) continue;
      int32_t v[kWords]; for (int i = 0; i < kWords; ++i) v[i] = mail_[i].load(std::memory_order_relaxed);
      if (seq_.load(std::memory_order_acquire) != q) continue;                       // a request landed while reading: try again
      Settings s; unpackSet(v, s.a); unpackSet(v + kSetInts, s.b); s.midSide = v[2 * kSetInts] != 0; s.makeup = v[2 * kSetInts + 1] == 1 ? Makeup::Tube : Makeup::Clean;
      eq_.build(s, plan_); builtSeq_ = q; state_.store(kReady, std::memory_order_release);
    }
  }
  enum : int { kFree = 0, kReady = 1 };
  PassiveEq eq_; PassiveEq::Plan plan_;
  std::atomic<int32_t> mail_[kWords]; int32_t lastReq_[kWords] = {}; std::atomic<uint32_t> seq_{0}; uint32_t builtSeq_ = 0; std::atomic<int> state_{kFree}; std::atomic<bool> quit_{false}; std::thread worker_; int installs_ = 0;
};

}  // namespace eq
}  // namespace zerog
