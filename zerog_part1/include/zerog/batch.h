// ZERO-G texture generator: candidate batches. Several results are made from the vault, each with a name and a seed; the owner keeps or discards them,
// which feeds the learner. A candidate is saved as small text so a pick survives a crash. Platform-free, tested on the PC.
#pragma once
#include <cstdio>
#include <string>
#include <vector>
#include "names.h"
#include "vault.h"
#include "vibes.h"

namespace zerog {
namespace gen {

struct Candidate { std::string name; uint64_t seed = 0; ParamSet p; };
constexpr int kMaxBatch = 8;

inline std::vector<Candidate> makeBatch(const Vault& v, uint32_t firstStep, int n, const Ranges& r, const Cascade& cas, NameBook& names) {
  std::vector<Candidate> out; n = std::max(0, std::min(kMaxBatch, n));
  for (int k = 0; k < n; ++k) { Candidate c; c.seed = v.stepSeed(firstStep + uint32_t(k)); Rng rng(c.seed); c.p = randomise(r, cas, rng); c.name = names.take(c.seed); out.push_back(c); }
  return out;
}

inline std::string serialize(const Candidate& c) {
  std::string s = "candidate " + c.name + "\nseed " + std::to_string((unsigned long long)c.seed) + "\n"; char b[24];
  for (int i = 0; i < kParams; ++i) { snprintf(b, sizeof b, "%.5f\n", c.p.v[i]); s += b; } return s;
}
inline bool parseCandidate(const std::string& t, Candidate& out) {
  Candidate c; const size_t e = t.find('\n'); if (t.compare(0, 10, "candidate ") != 0 || e == std::string::npos) return false;
  c.name = t.substr(10, std::min<size_t>(e - 10, 40)); unsigned long long sd = 0; int n = 0;
  if (sscanf(t.c_str() + e + 1, "seed %llu\n%n", &sd, &n) < 1 || n <= 0) return false;
  c.seed = sd;
  const char* p = t.c_str() + e + 1 + n;
  for (int i = 0; i < kParams; ++i) { float v; int m = 0; if (sscanf(p, "%f\n%n", &v, &m) != 1 || m <= 0 || !(v == v)) return false; c.p.v[i] = clamp01(v); p += m; }
  out = c; return true;
}

}  // namespace gen
}  // namespace zerog
