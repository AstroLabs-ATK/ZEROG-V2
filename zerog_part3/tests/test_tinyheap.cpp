#include <vector>
#include <cstring>
#include "harness.h"
#include "zerog/tinyheap.h"
void run_tinyheap() {
  using zerog::TinyHeap;
  std::vector<unsigned char> mem(64 * 1024 + 7); TinyHeap h; h.init(mem.data() + 3, 64 * 1024);
  const size_t total = h.freeBytes();
  // TH1 alignment, distinct non-overlapping blocks that keep their contents
  { std::vector<std::pair<unsigned char*, size_t>> v; bool ok = true; unsigned s = 5;
    for (int i = 0; i < 200; ++i) { s = s * 1664525u + 1013904223u; size_t n = 1 + (s >> 20) % 200; auto* p = static_cast<unsigned char*>(h.alloc(n)); if (!p) break;
      ok = ok && (reinterpret_cast<uintptr_t>(p) % 16 == 0); std::memset(p, i & 255, n); v.push_back({p, n}); }
    for (size_t i = 0; i < v.size(); ++i) for (size_t k = 0; k < v[i].second; ++k) ok = ok && v[i].first[k] == (i & 255);
    for (auto& q : v) h.free(q.first);
    TRUE_("TH1", "tinyheap", "200 allocations are 16-byte aligned, never overlap and keep their data", ok && v.size() == 200);
    TRUE_("TH2", "tinyheap", "freeing everything merges back into a single block of the original size", h.blocks() == 1 && h.freeBytes() == total); }
  // TH3 random churn with live-data checks, then full recovery
  { std::vector<std::pair<unsigned char*, size_t>> live; bool ok = true; unsigned s = 77;
    for (int i = 0; i < 20000; ++i) { s = s * 1664525u + 1013904223u;
      if ((s >> 28) < 9 || live.empty()) { size_t n = 1 + (s >> 8) % 900; auto* p = static_cast<unsigned char*>(h.alloc(n)); if (p) { std::memset(p, int(n & 255), n); live.push_back({p, n}); } }
      else { size_t k = (s >> 8) % live.size(); auto q = live[k]; for (size_t j = 0; j < q.second; ++j) ok = ok && q.first[j] == (q.second & 255); h.free(q.first); live[k] = live.back(); live.pop_back(); } }
    for (auto& q : live) h.free(q.first);
    TRUE_("TH3", "tinyheap", "20000 random allocs/frees keep every live block intact and the heap recovers fully", ok && h.blocks() == 1 && h.freeBytes() == total); }
  // TH4 exhaustion and misuse
  { std::vector<void*> v; void* p; while ((p = h.alloc(1000)) != nullptr) v.push_back(p);
    bool exhausted = !v.empty() && h.alloc(1000) == nullptr;
    h.free(nullptr); h.free(reinterpret_cast<void*>(mem.data() + 100)); std::vector<unsigned char> other(256); h.free(other.data() + 64); if (!v.empty()) { h.free(v[0]); h.free(v[0]); }   // foreign and double frees are ignored
    for (size_t i = 1; i < v.size(); ++i) h.free(v[i]);
    bool again = h.alloc(1000) != nullptr;
    TRUE_("TH4", "tinyheap", "exhaustion returns null, foreign/double frees are ignored, memory is reusable afterwards", exhausted && again); }
}
