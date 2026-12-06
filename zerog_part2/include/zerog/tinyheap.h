// Tiny first-fit heap over a caller-supplied buffer (header-only, no libc). Used by the in-game plugins: newlib's malloc would
// reserve a 128 MB block inside the game's address space, so the plugins carry a small private heap instead.
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace zerog {
class TinyHeap {
 public:
  void init(void* base, size_t size) {
    uintptr_t a = (reinterpret_cast<uintptr_t>(base) + 15u) & ~uintptr_t(15);
    size_t usable = size - size_t(a - reinterpret_cast<uintptr_t>(base));
    usable &= ~size_t(15);
    first_ = reinterpret_cast<Block*>(a);
    end_ = reinterpret_cast<uint8_t*>(a) + usable;
    first_->size = usable - kHdr; first_->used = 0; first_->prevSize = 0; first_->magic = kMagic;
    lock_.clear();
  }
  void* alloc(size_t n) {
    if (!first_ || n == 0) n = n ? n : 1;
    n = (n + 15u) & ~size_t(15);
    Lock g(lock_);
    for (Block* b = first_; reinterpret_cast<uint8_t*>(b) < end_; b = next(b)) {
      if (b->used || b->size < n) continue;
      if (b->size >= n + kHdr + 16) {            // split
        Block* r = reinterpret_cast<Block*>(reinterpret_cast<uint8_t*>(b) + kHdr + n);
        r->size = b->size - n - kHdr; r->used = 0; r->magic = kMagic; r->prevSize = n;
        b->size = n;
        Block* nn = next(r); if (reinterpret_cast<uint8_t*>(nn) < end_) nn->prevSize = r->size;
      }
      b->used = 1;
      return reinterpret_cast<uint8_t*>(b) + kHdr;
    }
    return nullptr;
  }
  void free(void* p) {
    if (!p || !first_) return;
    Lock g(lock_);
    if ((reinterpret_cast<uintptr_t>(p) & 15u) != 0) return;   // never one of ours
    Block* b = reinterpret_cast<Block*>(static_cast<uint8_t*>(p) - kHdr);
    if (reinterpret_cast<uint8_t*>(b) < reinterpret_cast<uint8_t*>(first_) || reinterpret_cast<uint8_t*>(b) >= end_ || b->magic != kMagic || !b->used) return;   // ignore foreign or double frees
    b->used = 0;
    Block* n = next(b);
    if (reinterpret_cast<uint8_t*>(n) < end_ && !n->used) { b->size += kHdr + n->size; }          // merge with the next block
    n = next(b); if (reinterpret_cast<uint8_t*>(n) < end_) n->prevSize = b->size;
    if (b != first_ && b->prevSize) {                                                           // merge with the previous block
      Block* pv = reinterpret_cast<Block*>(reinterpret_cast<uint8_t*>(b) - kHdr - b->prevSize);
      if (!pv->used) { pv->size += kHdr + b->size; n = next(pv); if (reinterpret_cast<uint8_t*>(n) < end_) n->prevSize = pv->size; }
    }
  }
  size_t freeBytes() const { size_t t = 0; for (Block* b = first_; reinterpret_cast<uint8_t*>(b) < end_; b = next(b)) if (!b->used) t += b->size; return t; }
  size_t blocks() const { size_t t = 0; for (Block* b = first_; reinterpret_cast<uint8_t*>(b) < end_; b = next(b)) ++t; return t; }
 private:
  struct Block { size_t size; size_t prevSize; uint32_t used; uint32_t magic; };   // 16 bytes on a 32-bit CPU, 24 on a 64-bit PC (rounded below)
  static constexpr size_t kHdr = (sizeof(Block) + 15u) & ~size_t(15);
  static constexpr uint32_t kMagic = 0x5A47484Bu;
  struct Lock { std::atomic_flag& f; explicit Lock(std::atomic_flag& x) : f(x) { while (f.test_and_set(std::memory_order_acquire)) {} } ~Lock() { f.clear(std::memory_order_release); } };
  static Block* next(const Block* b) { return reinterpret_cast<Block*>(const_cast<uint8_t*>(reinterpret_cast<const uint8_t*>(b)) + kHdr + b->size); }
  Block* first_ = nullptr; uint8_t* end_ = nullptr; std::atomic_flag lock_ = ATOMIC_FLAG_INIT;
};
}  // namespace zerog
