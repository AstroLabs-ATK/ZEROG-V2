// Playback plumbing for ZERO-G PLAYER: a lock-free single-producer/single-consumer ring of 16-bit stereo frames, a transport that
// pulls from it with 5 ms fades (so pause/seek/stop never click) and reports track boundaries, and a track queue with repeat/shuffle.
// Platform-free, header-only, tested on PC. The reader thread writes the ring; the audio thread calls Transport::render.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace zerog {
namespace play {

class Ring {
 public:
  void init(size_t frames) {
    cap_ = 1; while (cap_ < frames) cap_ <<= 1; mask_ = cap_ - 1; buf_.assign(cap_ * 2, 0); head_.store(0); tail_.store(0);
  }
  size_t capacity() const { return cap_; }
  size_t readable() const { return head_.load(std::memory_order_acquire) - tail_.load(std::memory_order_acquire); }
  size_t writable() const { return cap_ - readable(); }
  size_t write(const int16_t* src, size_t frames) {   // producer only
    const size_t h = head_.load(std::memory_order_relaxed), t = tail_.load(std::memory_order_acquire);
    const size_t n = std::min(frames, cap_ - (h - t));
    for (size_t i = 0; i < n; ++i) { const size_t p = ((h + i) & mask_) * 2; buf_[p] = src[2 * i]; buf_[p + 1] = src[2 * i + 1]; }
    head_.store(h + n, std::memory_order_release); return n;
  }
  size_t read(int16_t* dst, size_t frames) {          // consumer only
    const size_t t = tail_.load(std::memory_order_relaxed), h = head_.load(std::memory_order_acquire);
    const size_t n = std::min(frames, h - t);
    for (size_t i = 0; i < n; ++i) { const size_t p = ((t + i) & mask_) * 2; dst[2 * i] = buf_[p]; dst[2 * i + 1] = buf_[p + 1]; }
    tail_.store(t + n, std::memory_order_release); return n;
  }
  // Drops everything. Call only while the producer is paused and the transport is silent.
  void clear() { tail_.store(head_.load(std::memory_order_acquire), std::memory_order_release); }
 private:
  std::vector<int16_t> buf_; size_t cap_ = 0, mask_ = 0; std::atomic<size_t> head_{0}, tail_{0};
};

class Transport {
 public:
  static constexpr int kFadeFrames = 240;             // 5 ms at 48 kHz
  void attach(Ring* r) { ring_ = r; }
  void play() { playing_.store(true, std::memory_order_release); }
  void pause() { playing_.store(false, std::memory_order_release); }
  void stopFade() { pause(); }
  bool playing() const { return playing_.load(std::memory_order_acquire); }
  bool silent() const { return silent_.load(std::memory_order_acquire); }       // paused and the fade-out has finished
  uint64_t framesPlayed() const { return played_.load(std::memory_order_acquire); }
  uint64_t underruns() const { return underruns_.load(std::memory_order_acquire); }
  int currentTrack() const { return track_.load(std::memory_order_acquire); }
  // Producer: the audio written to the ring from cumulative frame `frame` onward belongs to `track`.
  bool pushBoundary(uint64_t frame, int track) {
    const uint32_t h = bHead_.load(std::memory_order_relaxed), t = bTail_.load(std::memory_order_acquire);
    if (h - t >= kBounds) return false;
    b_[h % kBounds] = {frame, track}; bHead_.store(h + 1, std::memory_order_release); return true;
  }
  // Consumer side, only while silent and the producer is idle (used for seeks): drop queued audio and boundaries.
  void flush() { if (ring_) ring_->clear(); bTail_.store(bHead_.load(std::memory_order_acquire), std::memory_order_release); }
  // Audio thread: fills `out` with `frames` stereo frames.
  void render(int16_t* out, size_t frames) {
    if (!ring_ || !out) return;
    const bool pl = playing_.load(std::memory_order_acquire); const float step = 1.0f / float(kFadeFrames);
    size_t k = frames; if (!pl) { if (g_ <= 0.f) k = 0; else k = std::min(frames, size_t(std::ceil(g_ / step))); }
    if (tmp_.size() < k * 2) tmp_.resize(k * 2);
    const size_t got = k ? ring_->read(tmp_.data(), k) : 0; const float target = pl ? 1.0f : 0.0f; size_t under = 0;
    for (size_t i = 0; i < frames; ++i) {
      if (i < k) {
        const float d = target - g_; g_ += d > step ? step : (d < -step ? -step : d);
        if (i < got) { out[2 * i] = int16_t(tmp_[2 * i] * g_); out[2 * i + 1] = int16_t(tmp_[2 * i + 1] * g_); }
        else { out[2 * i] = out[2 * i + 1] = 0; ++under; }
      } else { out[2 * i] = out[2 * i + 1] = 0; }
    }
    if (g_ < 1e-6f && !pl) g_ = 0.f;
    const uint64_t p = played_.load(std::memory_order_relaxed) + got; played_.store(p, std::memory_order_release);
    if (under) underruns_.fetch_add(under, std::memory_order_acq_rel);
    uint32_t t = bTail_.load(std::memory_order_relaxed); const uint32_t h = bHead_.load(std::memory_order_acquire);
    while (t != h && b_[t % kBounds].frame <= p) { track_.store(b_[t % kBounds].track, std::memory_order_release); ++t; }
    bTail_.store(t, std::memory_order_release);
    silent_.store(!pl && g_ == 0.f, std::memory_order_release);
  }
 private:
  struct Bound { uint64_t frame = 0; int track = 0; };
  static constexpr uint32_t kBounds = 16;
  Ring* ring_ = nullptr; std::atomic<bool> playing_{false}, silent_{true}; float g_ = 0.f; std::vector<int16_t> tmp_;
  std::atomic<uint64_t> played_{0}, underruns_{0}; std::atomic<int> track_{-1};
  Bound b_[kBounds]; std::atomic<uint32_t> bHead_{0}, bTail_{0};
};

enum Repeat { RepeatOff = 0, RepeatOne, RepeatAll };

class Queue {
 public:
  void set(int count, int start) { n_ = count < 0 ? 0 : count; start_ = n_ ? std::max(0, std::min(start, n_ - 1)) : 0; rebuild(start_); }
  void setRepeat(Repeat r) { rep_ = r; }
  void setShuffle(bool on, uint32_t seed) { const int cur = current(); shuf_ = on; seed_ = seed ? seed : 1u; rebuild(cur < 0 ? 0 : cur); }
  int count() const { return n_; }
  int current() const { return n_ ? order_[size_t(pos_)] : -1; }
  int next() {                                   // -1 at the end when repeat is off
    if (!n_) return -1;
    if (rep_ == RepeatOne) return current();
    if (pos_ + 1 < n_) { ++pos_; return current(); }
    if (rep_ == RepeatAll) { const int last = order_[size_t(n_ - 1)]; if (shuf_) { shuffleOrder(); if (n_ > 1 && order_[0] == last) std::swap(order_[0], order_[1]); } pos_ = 0; return current(); }
    return -1;
  }
  int prev() {                                   // at the start this restarts the current item (or wraps with repeat-all)
    if (!n_) return -1;
    if (pos_ > 0) --pos_; else if (rep_ == RepeatAll) pos_ = n_ - 1;
    return current();
  }
 private:
  void rebuild(int first) {
    order_.resize(size_t(n_)); for (int i = 0; i < n_; ++i) order_[size_t(i)] = i; pos_ = 0; if (!n_) return;
    if (shuf_) { shuffleOrder(); for (int i = 0; i < n_; ++i) if (order_[size_t(i)] == first) { std::swap(order_[0], order_[size_t(i)]); break; } }
    else pos_ = first;
  }
  void shuffleOrder() { for (int i = n_ - 1; i > 0; --i) { seed_ = seed_ * 1664525u + 1013904223u; const int j = int((seed_ >> 8) % uint32_t(i + 1)); std::swap(order_[size_t(i)], order_[size_t(j)]); } }
  int n_ = 0, start_ = 0, pos_ = 0; Repeat rep_ = RepeatOff; bool shuf_ = false; uint32_t seed_ = 1; std::vector<int> order_;
};

}  // namespace play
}  // namespace zerog
