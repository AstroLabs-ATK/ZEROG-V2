// Tests for include/zerog/wavwrite.h (ZERO-G SUMMER output writer): SW1-SW5.
#include <cmath>
#include <cstring>
#include <vector>
#include "harness.h"
#include "zerog/dither.h"
#include "zerog/wav.h"
#include "zerog/wavwrite.h"
using namespace zerog;

static std::vector<uint8_t> makeFile(wav::Fmt f, uint32_t rate, uint16_t ch, const std::vector<float>& x, size_t frames, dither::Tpdf* d) {
  std::vector<uint8_t> h = wav::makeHeader(f, rate, ch, frames);
  std::vector<uint8_t> body(frames * ch * wav::bytesPerSample(f) + 16);
  const size_t n = wav::encode(f, x.data(), frames, ch, body.data(), body.size(), d);
  h.insert(h.end(), body.begin(), body.begin() + n);
  return h;
}

void run_summer_io() {
  const wav::Fmt fmts[3] = {wav::Fmt::Pcm16, wav::Fmt::Pcm24, wav::Fmt::Float32};
  const uint16_t bitsOf[3] = {16, 24, 32};
  // SW1 header parses back to the same rate / channels / frames / depth for each format
  for (int k = 0; k < 3; ++k) {
    std::vector<float> x(2 * 10, 0.25f);
    auto f = makeFile(fmts[k], 96000, 2, x, 10, nullptr);
    wav::Info in = wav::parse(f.data(), f.size(), f.size());
    const char* ids[3] = {"SW1a", "SW1b", "SW1c"};
    TRUE_(ids[k], "summer_io", "header round trip: rate, channels, frames, bits, float flag",
          in.ok && in.sampleRate == 96000 && in.channels == 2 && in.frames == 10 && in.bits == bitsOf[k] && in.isFloat == (k == 2));
  }
  // SW2 sample round trip through wav::decode
  {
    const size_t N = 4000; std::vector<float> x(2 * N);
    for (size_t i = 0; i < N; ++i) { x[2 * i] = 0.9f * std::sin(0.01f * float(i)); x[2 * i + 1] = -0.7f * std::sin(0.013f * float(i) + 1.f); }
    double err[3] = {0, 0, 0};
    for (int k = 0; k < 3; ++k) {
      dither::Tpdf d(7);
      auto f = makeFile(fmts[k], 48000, 2, x, N, k == 0 ? &d : nullptr);
      wav::Info in = wav::parse(f.data(), f.size(), f.size());
      std::vector<float> y(2 * N, 0.f);
      if (in.ok) wav::decode(in, f.data() + in.dataOffset, N, y.data());
      for (size_t i = 0; i < 2 * N; ++i) err[k] = std::max(err[k], double(std::fabs(y[i] - x[i])));
    }
    MAX_("SW2a", "summer_io", "Pcm16 with TPDF dither: max error within 2 LSB of 16 bit", err[0], 2.0 / 32768.0, "FS");
    MAX_("SW2b", "summer_io", "Pcm24: max error within 1 LSB of 24 bit", err[1], 1.0 / 8388608.0, "FS");
    NEAR_("SW2c", "summer_io", "Float32 round trip is exact", err[2], 0.0, 0.0, "FS");
  }
  // SW3 full scale, overs and NaN never wrap
  {
    std::vector<float> x = {1.0f, -1.0f, 2.5f, -3.0f, NAN, INFINITY, -INFINITY, 0.0f};
    bool ok = true; double worst = 0;
    for (int k = 0; k < 3; ++k) {
      auto f = makeFile(fmts[k], 48000, 2, x, 4, nullptr);
      wav::Info in = wav::parse(f.data(), f.size(), f.size());
      std::vector<float> y(8, 9.f);
      if (in.ok) wav::decode(in, f.data() + in.dataOffset, 4, y.data()); else ok = false;
      for (float v : y) { if (!(v == v) || std::fabs(v) > 16.f) ok = false; }
      if (k < 2) { // integer formats: overs clamp to +-1, same sign as the input
        ok = ok && y[2] > 0.99f && y[2] <= 1.f && y[3] < -0.99f && y[3] >= -1.f && y[4] == 0.f;
        worst = std::max(worst, double(std::fabs(y[2])));
      } else ok = ok && y[4] == 0.f;
    }
    TRUE_("SW3", "summer_io", "overs clamp with the right sign, NaN and Inf write finite values, nothing wraps", ok);
  }
  // SW4 capacity too small: returns 0 and writes nothing
  {
    std::vector<float> x(2 * 8, 0.5f); std::vector<uint8_t> b(8 * 2 * 3, 0xAB);
    const size_t n = wav::encode(wav::Fmt::Pcm24, x.data(), 8, 2, b.data(), b.size() - 1, nullptr);
    bool untouched = true; for (uint8_t v : b) if (v != 0xAB) untouched = false;
    TRUE_("SW4", "summer_io", "capacity too small returns 0 and leaves the buffer untouched", n == 0 && untouched);
  }
  // SW5 one frame, odd frame counts, mono, and header for a file too large for RIFF
  {
    bool ok = true;
    for (size_t frames : {size_t(1), size_t(3), size_t(1023)}) {
      for (uint16_t ch : {uint16_t(1), uint16_t(2)}) {
        std::vector<float> x(frames * ch, 0.125f);
        auto f = makeFile(wav::Fmt::Pcm24, 44100, ch, x, frames, nullptr);
        wav::Info in = wav::parse(f.data(), f.size(), f.size());
        ok = ok && in.ok && in.frames == frames && in.channels == ch && in.sampleRate == 44100;
      }
    }
    TRUE_("SW5a", "summer_io", "1, 3 and 1023 frames, mono and stereo, parse back exactly", ok);
    const auto huge = wav::makeHeader(wav::Fmt::Pcm24, 48000, 2, uint64_t(1) << 31);
    TRUE_("SW5b", "summer_io", "a file too big for a RIFF header is refused (empty header), not written wrong", huge.empty());
  }
}
