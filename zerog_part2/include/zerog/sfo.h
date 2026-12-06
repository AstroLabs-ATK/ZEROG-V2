// Minimal, bounds-checked reader for PARAM.SFO (title lookup). Never reads outside the buffer it is given.
#pragma once
#include <cstdint>
#include <cstring>
namespace zerog {
namespace sfo {
inline uint32_t rd32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
inline uint16_t rd16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
// Copies the string value stored under `key` (e.g. "TITLE", "TITLE_ID") into out. Returns false if absent or malformed.
inline bool getString(const uint8_t* d, size_t size, const char* key, char* out, size_t outSize) {
  if (!d || size < 20 || outSize == 0) return false;
  if (std::memcmp(d, "\0PSF", 4) != 0) return false;
  const uint32_t keyTab = rd32(d + 8), dataTab = rd32(d + 12), count = rd32(d + 16);
  if (keyTab > size || dataTab > size || count > 512 || 20 + size_t(count) * 16 > size) return false;
  for (uint32_t i = 0; i < count; ++i) {
    const uint8_t* e = d + 20 + size_t(i) * 16;
    const uint32_t ko = keyTab + rd16(e), len = rd32(e + 4), dof = dataTab + rd32(e + 12);
    if (ko >= size) continue;
    size_t kl = 0; while (ko + kl < size && d[ko + kl] && kl < 64) ++kl;
    if (ko + kl >= size || std::strlen(key) != kl || std::memcmp(d + ko, key, kl) != 0) continue;
    if (rd16(e + 2) != 0x0204 && rd16(e + 2) != 0x0004) return false;   // not a UTF-8 string
    if (dof > size || len > size - dof) return false;
    size_t n = len < outSize - 1 ? len : outSize - 1;
    std::memcpy(out, d + dof, n); out[n] = 0;
    for (size_t k = 0; k < n; ++k) if (out[k] == 0) { n = k; break; }
    out[n] = 0;
    for (size_t k = 0; k < n; ++k) if (out[k] == '\n' || out[k] == '\r') out[k] = ' ';
    return true;
  }
  return false;
}
}  // namespace sfo
}  // namespace zerog
