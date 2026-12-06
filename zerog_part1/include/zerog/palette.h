// ZERO-G PLAYER palette: muted greys with jewel tones. Colours are ABGR (vita2d RGBA8 layout: 0xAABBGGRR).
#pragma once
#include <cstdint>

namespace zerog {
namespace pal {

constexpr uint32_t rgb(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) { return (uint32_t(a) << 24) | (uint32_t(b) << 16) | (uint32_t(g) << 8) | uint32_t(r); }
constexpr uint32_t graphite = rgb(0x17, 0x18, 0x1C), panel = rgb(0x22, 0x24, 0x2A), text = rgb(0xC9, 0xCB, 0xD1), dim = rgb(0x7C, 0x80, 0x8A);
constexpr uint32_t rubellite = rgb(0xB0, 0x3A, 0x74), ruby = rgb(0xA3, 0x28, 0x3F), sapphire = rgb(0x3E, 0x64, 0xA0), emerald = rgb(0x2F, 0x84, 0x66), amethyst = rgb(0x7A, 0x52, 0x99);
constexpr uint32_t silver = rgb(0xB9, 0xBC, 0xC2), silverDark = rgb(0x6E, 0x71, 0x79), orange = rgb(0xE0, 0x7B, 0x2E), recess = rgb(0x0E, 0x0F, 0x12);
constexpr uint32_t citrine = rgb(0xD2, 0xA5, 0x3C), aquamarine = rgb(0x45, 0xB5, 0xAD), moonstone = rgb(0xE8, 0xE6, 0xE1);

inline uint32_t withAlpha(uint32_t c, float a) { a = a < 0.f ? 0.f : (a > 1.f ? 1.f : (a == a ? a : 0.f)); return (c & 0x00FFFFFFu) | (uint32_t(a * 255.f + 0.5f) << 24); }
inline uint32_t mix(uint32_t a, uint32_t b, float t) {
  t = t < 0.f ? 0.f : (t > 1.f ? 1.f : (t == t ? t : 0.f)); uint32_t o = 0;
  for (int s = 0; s < 32; s += 8) { const float ca = float((a >> s) & 255u), cb = float((b >> s) & 255u); o |= uint32_t(ca + (cb - ca) * t + 0.5f) << s; }
  return o;
}

}  // namespace pal
}  // namespace zerog
