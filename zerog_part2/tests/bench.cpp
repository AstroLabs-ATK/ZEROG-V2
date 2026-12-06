// Host cost benchmark. NOT the Vita: it only gives relative numbers and operation counts.
// The same file is meant to be rebuilt with VitaSDK later and run on the console.
#include <chrono>
#include <cstdio>
#include "zerog/dsp.h"
#include "zerog/features.h"

using namespace zerog;

template <class F>
static double secondsFor(int blocks, int block, F&& fn) {
  auto t0 = std::chrono::steady_clock::now();
  for (int b = 0; b < blocks; ++b) fn(block);
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

int main() {
  const int fs = 48000, seconds = 20, block = 256, blocks = fs * seconds / block;
  volatile float sink = 0.f;
  float phase = 0.f;
  auto sine = [&]() {
    phase += 2.f * kPi * 220.f / float(fs);
    if (phase > 2.f * kPi) phase -= 2.f * kPi;
    return 0.8f * std::sin(phase);
  };
  auto cheapTanh = [](float v) {  // rational approximation, what a handheld would use instead of std::tanh
    float x2 = v * v;
    return v * (27.f + x2) / (27.f + 9.f * x2);
  };
  Oversampler<4> osL, osR;
  Oversampler<2> os2L, os2R;
  Crusher cr;
  cr.bits = 12;
  cr.rateDiv = 1.8f;
  cr.reset();
  Limiter lim;
  double tCrush = secondsFor(blocks, block, [&](int n) {
    for (int i = 0; i < n; ++i) sink = sink + cr.process(sine());
  });
  double tOs4 = secondsFor(blocks, block, [&](int n) {
    for (int i = 0; i < n; ++i) {
      float x = sine();
      sink = sink + osL.process(x, cheapTanh) + osR.process(x, cheapTanh);
    }
  });
  double tOs2 = secondsFor(blocks, block, [&](int n) {
    for (int i = 0; i < n; ++i) {
      float x = sine();
      sink = sink + os2L.process(x, cheapTanh) + os2R.process(x, cheapTanh);
    }
  });
  double tLim = secondsFor(blocks, block, [&](int n) {
    for (int i = 0; i < n; ++i) {
      float l = sine() * 1.6f, r = l;
      lim.process(l, r);
      sink = sink + l + r;
    }
  });
  auto rt = [&](double t) { return double(seconds) / t; };
  std::printf("host, -O2, stereo, %d s of audio per test (x realtime, higher is cheaper):\n", seconds);
  std::printf("  crusher (mono)            %8.0f x   %6.3f %% of one core\n", rt(tCrush), 100.0 / rt(tCrush));
  std::printf("  4x oversampled saturator  %8.0f x   %6.3f %% of one core   (%d MAC/sample/channel)\n", rt(tOs4), 100.0 / rt(tOs4), Oversampler<4>::macsPerSample());
  std::printf("  2x oversampled saturator  %8.0f x   %6.3f %% of one core   (%d MAC/sample/channel)\n", rt(tOs2), 100.0 / rt(tOs2), Oversampler<2>::macsPerSample());
  std::printf("  summing limiter (stereo)  %8.0f x   %6.3f %% of one core\n", rt(tLim), 100.0 / rt(tLim));
  const double macs4 = double(Oversampler<4>::macsPerSample()) * 2 * fs;
  std::printf("4x oversampling stereo: %.1f million MAC/s at 48 kHz (count, not a Vita measurement)\n", macs4 / 1e6);
  Image im(640, 480);
  for (size_t i = 0; i < im.rgb.size(); ++i) im.rgb[i] = uint8_t(i * 31u);
  auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < 50; ++i) sink = sink + extractFeatures(im).detail;
  std::printf("photo features 640x480: %.2f ms per frame on host\n",
              std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 50.0);
  return 0;
}
