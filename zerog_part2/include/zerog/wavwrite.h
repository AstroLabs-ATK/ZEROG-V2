// WAV writing for ZERO-G SUMMER: 16-bit (optionally TPDF dithered), 24-bit and 32-bit float, mono or stereo.
// Pure functions on memory; the app does the file I/O (temp name, then rename). Platform-free; tests: tests/test_summer_io.cpp.
// Design calls: integer formats clamp to full scale; NaN becomes 0; float output limits to +-16 and NaN/Inf become 0 / +-16.
// A file whose data would not fit a 32-bit RIFF size is refused (empty header): RF64 is not written.
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>
#include "zerog/dither.h"

namespace zerog {
namespace wav {

enum class Fmt { Pcm16, Pcm24, Float32 };
inline size_t bytesPerSample(Fmt f) { return f == Fmt::Pcm16 ? 2u : (f == Fmt::Pcm24 ? 3u : 4u); }

namespace wdetail {
inline void put16(std::vector<uint8_t>& v, uint32_t x) { v.push_back(uint8_t(x)); v.push_back(uint8_t(x >> 8)); }
inline void put32(std::vector<uint8_t>& v, uint32_t x) { put16(v, x & 0xFFFFu); put16(v, x >> 16); }
inline void tag(std::vector<uint8_t>& v, const char* t) { v.insert(v.end(), t, t + 4); }
}  // namespace wdetail

// 44-byte header. Returns an empty vector for unsupported arguments or a file too large for RIFF.
inline std::vector<uint8_t> makeHeader(Fmt f, uint32_t rate, uint16_t ch, uint64_t frames) {
  using namespace wdetail;
  std::vector<uint8_t> v;
  if (ch < 1 || ch > 2 || rate < 1000 || rate > 768000) return v;
  const uint64_t dataBytes = frames * ch * bytesPerSample(f);
  if (dataBytes + 36 > 0xFFFFFFFFull) return v;
  const uint16_t bits = uint16_t(bytesPerSample(f) * 8);
  const uint16_t align = uint16_t(ch * bytesPerSample(f));
  tag(v, "RIFF"); put32(v, uint32_t(dataBytes + 36)); tag(v, "WAVE");
  tag(v, "fmt "); put32(v, 16); put16(v, f == Fmt::Float32 ? 3u : 1u); put16(v, ch); put32(v, rate); put32(v, rate * align); put16(v, align); put16(v, bits);
  tag(v, "data"); put32(v, uint32_t(dataBytes));
  return v;
}

// Encodes `frames` interleaved frames (ch channels) into out. Returns the bytes written, or 0 (and writes nothing) if cap is too small.
// d is used for Pcm16 only; nullptr rounds without dither.
inline size_t encode(Fmt f, const float* in, size_t frames, uint16_t ch, uint8_t* out, size_t cap, dither::Tpdf* d) {
  if (!in || !out || ch < 1 || ch > 2) return 0;
  const size_t n = frames * ch, bytes = n * bytesPerSample(f);
  if (bytes > cap) return 0;
  for (size_t i = 0; i < n; ++i) {
    float x = in[i];
    uint8_t* p = out + i * bytesPerSample(f);
    if (f == Fmt::Pcm16) {
      int32_t q;
      if (d) q = d->quant(x);
      else { if (!(x == x)) x = 0.f; float v = std::floor(x * 32768.0f + 0.5f); q = v > 32767.f ? 32767 : (v < -32768.f ? -32768 : int32_t(v)); }
      p[0] = uint8_t(q); p[1] = uint8_t(q >> 8);
    } else if (f == Fmt::Pcm24) {
      int32_t q;
      if (!(x == x)) q = 0; else { double v = std::floor(double(x) * 8388608.0 + 0.5); q = v > 8388607.0 ? 8388607 : (v < -8388608.0 ? -8388608 : int32_t(v)); }
      p[0] = uint8_t(q); p[1] = uint8_t(q >> 8); p[2] = uint8_t(q >> 16);
    } else {
      if (!(x == x)) x = 0.f; else if (x > 16.f) x = 16.f; else if (x < -16.f) x = -16.f;
      uint32_t u; std::memcpy(&u, &x, 4);
      p[0] = uint8_t(u); p[1] = uint8_t(u >> 8); p[2] = uint8_t(u >> 16); p[3] = uint8_t(u >> 24);
    }
  }
  return bytes;
}

}  // namespace wav
}  // namespace zerog
