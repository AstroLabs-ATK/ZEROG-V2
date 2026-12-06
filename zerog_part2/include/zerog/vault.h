// ZERO-G texture generator: the vault. Three dials of 0..99 give a combination; the combination and a step number give every random draw,
// so any result can be recalled exactly. Dials turn like a tumbler lock. Platform-free, tested on the PC.
#pragma once
#include <cstdio>
#include <cstring>
#include <string>
#include "common.h"

namespace zerog {
namespace gen {

struct Vault {
  static constexpr int kDials = 3, kSteps = 100;
  uint8_t dial[kDials] = {0, 0, 0};
  uint64_t seed() const { return mix64(uint64_t(dial[0]) * 10000u + uint64_t(dial[1]) * 100u + dial[2] + 0xA5A5ull); }
  uint64_t stepSeed(uint32_t step) const { return mix64(seed() ^ (uint64_t(step) * 0x9E3779B97F4A7C15ull)); }
  // Turns one dial by `clicks` (negative = other way), wrapping like a lock. Returns false for a bad dial number.
  bool turn(int which, int clicks) { if (which < 0 || which >= kDials) return false; const int v = ((int(dial[which]) + clicks) % kSteps + kSteps) % kSteps; dial[which] = uint8_t(v); return true; }
  std::string code() const { char b[16]; snprintf(b, sizeof b, "%02d-%02d-%02d", dial[0], dial[1], dial[2]); return b; }
  static bool parse(const char* s, Vault& out) {
    int a, b, c, n = 0; if (!s || sscanf(s, "%d-%d-%d%n", &a, &b, &c, &n) != 3) return false;
    if (a < 0 || a >= kSteps || b < 0 || b >= kSteps || c < 0 || c >= kSteps) return false;
    out.dial[0] = uint8_t(a); out.dial[1] = uint8_t(b); out.dial[2] = uint8_t(c); return true;
  }
  // A new combination from any number (a clock tick, a photo hash, a button press count).
  static Vault fromEntropy(uint64_t e) { const uint64_t m = mix64(e); Vault v; v.dial[0] = uint8_t(m % 100); v.dial[1] = uint8_t((m >> 16) % 100); v.dial[2] = uint8_t((m >> 32) % 100); return v; }
};

}  // namespace gen
}  // namespace zerog
