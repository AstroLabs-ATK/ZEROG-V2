// Runtime glue for user plugins that are linked with -nostartfiles (no crt0, so newlib is never initialised):
//  * operator new/delete use a private TinyHeap in the plugin's own .bss, never newlib's malloc (which would reserve 128 MB in the game);
//  * a few symbols the linker wants from libc/libstdc++ are defined as harmless stubs; none of them is ever called, because static
//    constructors do not run without crt0, so every global object here is built explicitly in module_start.
// Include from exactly one source file of a plugin and define ZG_PLUGIN_HEAP_BYTES before the include.
#pragma once
#include <new>
#include <stddef.h>
#include "zerog/tinyheap.h"

#ifndef ZG_PLUGIN_HEAP_BYTES
#define ZG_PLUGIN_HEAP_BYTES (256 * 1024)
#endif

namespace zgrt {
alignas(16) static unsigned char g_arena[ZG_PLUGIN_HEAP_BYTES];
alignas(16) static unsigned char g_heapMem[sizeof(zerog::TinyHeap)];
static zerog::TinyHeap* g_heap = nullptr;
static inline void heapInit() { if (!g_heap) { g_heap = new (g_heapMem) zerog::TinyHeap(); g_heap->init(g_arena, sizeof g_arena); } }
}  // namespace zgrt

void* operator new(size_t n) { zgrt::heapInit(); void* p = zgrt::g_heap->alloc(n); if (!p) for (;;) {} return p; }   // out of arena: should be unreachable (sizes are fixed and small)
void* operator new[](size_t n) { return operator new(n); }
void* operator new(size_t n, const std::nothrow_t&) noexcept { zgrt::heapInit(); return zgrt::g_heap->alloc(n); }
void* operator new[](size_t n, const std::nothrow_t&) noexcept { return operator new(n, std::nothrow); }
void operator delete(void* p) noexcept { if (zgrt::g_heap) zgrt::g_heap->free(p); }
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete(void* p, size_t) noexcept { operator delete(p); }
void operator delete[](void* p, size_t) noexcept { operator delete(p); }

extern "C" {
void* __dso_handle = nullptr;
void _free_vita_newlib(void) {}
}
