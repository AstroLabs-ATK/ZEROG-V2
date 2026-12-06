// TPDF dither and float -> 16-bit conversion for the Vita's 16-bit output port. Clamps; NaN becomes 0.
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
namespace zerog {
namespace dither {
class Tpdf {
 public:
  explicit Tpdf(uint32_t seed = 1) : s_(seed ? seed : 1u) {}
  int16_t quant(float x) {
    if (!(x == x)) return 0;
    const float r1 = next(), r2 = next();
    float v = x * 32768.0f + (r1 - r2);                 // triangular noise, +-1 LSB
    v = std::floor(v + 0.5f);
    if (v > 32767.0f) v = 32767.0f; else if (v < -32768.0f) v = -32768.0f;
    return int16_t(v);
  }
  void toInt16(const float* in, int16_t* out, size_t n) { for (size_t i = 0; i < n; ++i) out[i] = quant(in[i]); }
 private:
  float next() { s_ ^= s_ << 13; s_ ^= s_ >> 17; s_ ^= s_ << 5; return float(s_ >> 8) * (1.0f / 16777216.0f); }
  uint32_t s_;
};
}  // namespace dither
}  // namespace zerog
