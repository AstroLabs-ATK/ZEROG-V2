// Platform-free core of the ZERO-G USB bridge: the part that sits between a game's audio output and the USB plugin.
//  * TeeOut : the game's audio thread pushes its final 48 kHz stereo S16 block (lock-free, never waits); a worker thread pulls it,
//             converts to the USB rate (48 kHz passthrough, or 44.1 kHz through resample.h) and hands it to the kernel plugin.
//  * InjectIn: the worker pushes host->Vita stereo frames; the game's audio thread mixes them into its output block (saturating add).
// No Vita calls, no allocation after prepare(), header-only, tested on PC. NOTHING here has run on a Vita.
// The 44.1 kHz mode only converts the samples. The kernel plugin's USB descriptors must advertise 44.1 kHz too; that is not done yet.
#pragma once
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>
#include "zerog/playq.h"
#include "zerog/resample.h"

namespace zerog {
namespace usb {

enum Rate : uint32_t { Rate48 = 48000u, Rate441 = 44100u };

struct TeeStats { uint64_t pushed = 0, dropped = 0, converted = 0; };

// ---- Vita -> host -------------------------------------------------------------------------------------------------------------
class TeeOut {
 public:
  // maxBlockFrames: the largest block the game pushes in one call (the FX plugin accepts 64..1024). Allocates everything here.
  void prepare(size_t ringFrames, size_t maxBlockFrames) {
    ring_.init(ringFrames); maxBlock_ = maxBlockFrames ? maxBlockFrames : 1024;
    inF_.assign(maxBlock_ * 2, 0.f); outF_.assign((maxBlock_ * 2) + 64, 0.f); tmp16_.assign(maxBlock_ * 2, 0);
    rs_.init(48000, 44100); setRate(Rate48); stats_ = TeeStats{};
    // run the resampler once at full size so its internal buffers reach their final capacity before audio starts
    std::vector<float> z(maxBlock_ * 2, 0.f); rs_.process(z.data(), maxBlock_, outF_.data(), outF_.size() / 2); rs_.reset();
  }
  void setRate(Rate r) { rate_.store(uint32_t(r), std::memory_order_release); }
  Rate rate() const { return Rate(rate_.load(std::memory_order_acquire)); }
  // Audio thread. Never blocks. If the ring is full the newest frames are dropped and counted.
  size_t push(const int16_t* stereo, size_t frames) {
    if (!stereo || !frames) return 0;
    const size_t n = ring_.write(stereo, frames); pushedA_.fetch_add(n, std::memory_order_relaxed);
    if (n < frames) droppedA_.fetch_add(frames - n, std::memory_order_relaxed);
    return n;
  }
  // Worker thread only. Reads up to maxBlock input frames, writes converted S16 stereo into out (capacity outCap frames).
  // Returns frames written. At 48 kHz this is an exact copy.
  size_t pump(int16_t* out, size_t outCap) {
    if (!out || !outCap) return 0;
    size_t want = std::min(maxBlock_, ring_.readable());
    if (!want) return 0;
    if (rate() == Rate48) {
      want = std::min(want, outCap);
      return ring_.read(out, want);
    }
    const size_t got = ring_.read(tmp16_.data(), want);
    for (size_t i = 0; i < got * 2; ++i) inF_[i] = float(tmp16_[i]) * (1.0f / 32768.0f);
    const size_t n = rs_.process(inF_.data(), got, outF_.data(), std::min(outF_.size() / 2, outCap));
    for (size_t i = 0; i < n * 2; ++i) out[i] = clip16(outF_[i]);
    converted_ += got; return n;
  }
  size_t readableFrames() const { return ring_.readable(); }
  void flush() { ring_.clear(); rs_.reset(); }
  TeeStats stats() const { TeeStats s = stats_; s.pushed = pushedA_.load(); s.dropped = droppedA_.load(); s.converted = converted_; return s; }

 private:
  static int16_t clip16(float v) { v *= 32768.0f; if (v > 32767.f) v = 32767.f; if (v < -32768.f) v = -32768.f; return int16_t(v < 0 ? v - 0.5f : v + 0.5f); }
  play::Ring ring_; resample::Polyphase rs_; std::vector<float> inF_, outF_; std::vector<int16_t> tmp16_;
  size_t maxBlock_ = 1024; std::atomic<uint32_t> rate_{Rate48}; std::atomic<uint64_t> pushedA_{0}, droppedA_{0}; uint64_t converted_ = 0; TeeStats stats_;
};

// ---- host -> Vita -------------------------------------------------------------------------------------------------------------
class InjectIn {
 public:
  void prepare(size_t ringFrames) { ring_.init(ringFrames); gainQ8_.store(256); enabled_.store(false); underruns_.store(0); }
  void setEnabled(bool on) { enabled_.store(on, std::memory_order_release); if (!on) ring_.clear(); }
  void setGainQ8(uint32_t g) { gainQ8_.store(g > 1024 ? 1024 : g, std::memory_order_release); }   // 256 = unity
  // Worker thread: frames received from the host (48 kHz stereo S16).
  size_t feed(const int16_t* stereo, size_t frames) { return enabled_.load(std::memory_order_acquire) ? ring_.write(stereo, frames) : 0; }
  // Audio thread: adds host audio into the game's output block with saturation. Missing frames are counted, never waited for.
  void mixInto(int16_t* io, size_t frames) {
    if (!enabled_.load(std::memory_order_acquire) || !io || !frames) return;
    int16_t buf[2048]; size_t done = 0; const int32_t g = int32_t(gainQ8_.load(std::memory_order_acquire));
    while (done < frames) {
      const size_t n = std::min<size_t>(frames - done, 1024); const size_t got = ring_.read(buf, n);
      for (size_t i = 0; i < got * 2; ++i) {
        const int32_t v = int32_t(io[(done * 2) + i]) + ((int32_t(buf[i]) * g) >> 8);
        io[(done * 2) + i] = int16_t(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
      }
      if (got < n) { underruns_.fetch_add(n - got, std::memory_order_relaxed); break; }
      done += n;
    }
  }
  uint64_t underrunFrames() const { return underruns_.load(); }
  size_t readableFrames() const { return ring_.readable(); }

 private:
  play::Ring ring_; std::atomic<uint32_t> gainQ8_{256}; std::atomic<bool> enabled_{false}; std::atomic<uint64_t> underruns_{0};
};

// Latency a USB ring adds, in milliseconds, for a given prime depth and rate (the upstream plugin primes 6144 frames at 48 kHz = 128 ms).
inline double primeLatencyMs(size_t primeFrames, Rate r) { return 1000.0 * double(primeFrames) / double(uint32_t(r)); }

}  // namespace usb
}  // namespace zerog
