// ZERO-G texture generator: galactic names. 24 x 24 = 576 names, no repeats until all are used. Platform-free, tested on the PC.
#pragma once
#include <cstdint>
#include <string>

namespace zerog {
namespace gen {

constexpr int kNamePre = 24, kNameSuf = 24, kNames = kNamePre * kNameSuf;
inline const char* namePrefix(int i) {
  static const char* n[kNamePre] = {"Andromeda", "Orion", "Lyra", "Nebula", "Quasar", "Pulsar", "Cygnus", "Vega", "Sirius", "Perseid", "Magellan", "Draco",
    "Corona", "Halo", "Kepler", "Titan", "Europa", "Nova", "Zenith", "Cosmic", "Stellar", "Lunar", "Solar", "Void"};
  return n[((i % kNamePre) + kNamePre) % kNamePre];
}
inline const char* nameSuffix(int i) {
  static const char* n[kNameSuf] = {"Drift", "Bloom", "Tide", "Veil", "Echo", "Cradle", "Garden", "Orbit", "Haze", "Wake", "Lull", "Spiral",
    "Dust", "Choir", "Murmur", "Static", "Ember", "Glow", "Harbor", "Mirage", "Relay", "Eclipse", "Meridian", "Horizon"};
  return n[((i % kNameSuf) + kNameSuf) % kNameSuf];
}

class NameBook {
 public:
  NameBook() { reset(); }
  void reset() { for (uint32_t& w : used_) w = 0; count_ = 0; }
  int used() const { return count_; }
  // The name for a seed. A name already handed out is skipped, so names stay unique until all 576 are used, then the book starts over.
  std::string take(uint64_t seed) {
    if (count_ >= kNames) reset();
    int idx = int(seed % uint64_t(kNames));
    for (int k = 0; k < kNames; ++k) { const int j = (idx + k) % kNames; if (!(used_[j >> 5] & (1u << (j & 31)))) { used_[j >> 5] |= 1u << (j & 31); ++count_; return std::string(namePrefix(j / kNameSuf)) + " " + nameSuffix(j % kNameSuf); } }
    return "Unnamed";
  }
 private:
  uint32_t used_[(kNames + 31) / 32]; int count_ = 0;
};

}  // namespace gen
}  // namespace zerog
