// WAV reading for ZERO-G PLAYER: bounds-checked RIFF/WAVE header parser, sample decoder, and the format LED mapping.
// Supports PCM 16/24/32-bit and 32-bit float, mono or stereo, WAVE_FORMAT_EXTENSIBLE. Never reads outside the buffer it is given.
// Header-only, platform-free, tested on PC (tests/test_wav.cpp).
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace zerog {
namespace wav {

// Format LEDs, in the spirit of the iFi hip-dac 3: one for the sample-rate class, one for the bit depth.
// The jewel-tone colours for these live in palette.h.
enum Led { LedOff = 0, LedGrey, LedCitrine, LedAquamarine, LedMoonstone };
struct LedPair { Led rate = LedOff, depth = LedOff; };

inline LedPair ledColors(uint32_t rate, uint16_t bits, bool isFloat) {
  LedPair p;
  p.rate = (rate == 44100 || rate == 48000) ? LedCitrine : (rate >= 88200 ? LedMoonstone : LedGrey);
  if (!isFloat && bits == 16) p.depth = LedCitrine;
  else if (!isFloat && bits == 24) p.depth = LedAquamarine;
  else if (bits == 32) p.depth = LedMoonstone;          // 32-bit PCM or 32-bit float
  else p.depth = LedGrey;
  return p;
}

struct Info {
  bool ok = false; char error[48] = {0};
  uint16_t channels = 0, bits = 0; bool isFloat = false;
  uint32_t sampleRate = 0, blockAlign = 0;
  uint64_t dataOffset = 0, dataBytes = 0, frames = 0;
  char title[64] = {0}, artist[64] = {0};
};
inline LedPair ledFor(const Info& i) { return i.ok ? ledColors(i.sampleRate, i.bits, i.isFloat) : LedPair(); }

namespace detail {
inline uint16_t rd16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
inline uint32_t rd32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
inline Info fail(Info& in, const char* msg) { in.ok = false; std::strncpy(in.error, msg, sizeof in.error - 1); in.error[sizeof in.error - 1] = 0; return in; }
inline void copyText(char* dst, size_t cap, const uint8_t* src, size_t n) {
  size_t k = 0; for (size_t i = 0; i < n && k + 1 < cap && src[i]; ++i) { const uint8_t c = src[i]; dst[k++] = (c < 32 || c == 127) ? ' ' : char(c); } dst[k] = 0;
}
inline bool isKnownChunk(const uint8_t* p) {
  static const char* ids[] = {"LIST", "id3 ", "ID3 ", "fact", "cue ", "smpl", "bext", "iXML", "junk", "JUNK", "PEAK", "inst", "plst"};
  for (const char* id : ids) if (std::memcmp(p, id, 4) == 0) return true;
  return false;
}
}  // namespace detail

// d/size = the first bytes of the file (a few KB are enough); fileSize = the real size of the file.
inline Info parse(const uint8_t* d, size_t size, uint64_t fileSize) {
  using namespace detail;
  Info in;
  if (!d || size < 12) return fail(in, "file too short");
  if (std::memcmp(d, "RF64", 4) == 0) return fail(in, "RF64 is not supported");
  if (std::memcmp(d, "RIFF", 4) != 0) return fail(in, "not a RIFF file");
  if (std::memcmp(d + 8, "WAVE", 4) != 0) return fail(in, "not a WAVE file");
  uint64_t pos = 12; bool haveFmt = false;
  while (pos + 8 <= size) {
    const uint8_t* id = d + pos; const uint32_t csize = rd32(d + pos + 4); const uint64_t body = pos + 8;
    if (std::memcmp(id, "fmt ", 4) == 0) {
      if (csize < 16 || body + 16 > size) return fail(in, "bad fmt chunk");
      uint16_t tagv = rd16(d + body); const uint16_t ch = rd16(d + body + 2), ba = rd16(d + body + 12), bits = rd16(d + body + 14); const uint32_t rate = rd32(d + body + 4);
      if (tagv == 0xFFFE) { if (csize < 40 || body + 40 > size) return fail(in, "bad extensible fmt chunk"); tagv = rd16(d + body + 24); }
      if (tagv != 1 && tagv != 3) return fail(in, "unsupported format (not PCM or float)");
      if (ch < 1 || ch > 2) return fail(in, "unsupported channel count");
      if (tagv == 1 && bits != 16 && bits != 24 && bits != 32) return fail(in, "unsupported bit depth");
      if (tagv == 3 && bits != 32) return fail(in, "unsupported float depth");
      if (rate < 1000 || rate > 768000) return fail(in, "unsupported sample rate");
      if (ba != ch * bits / 8) return fail(in, "bad block alignment");
      in.channels = ch; in.bits = bits; in.isFloat = tagv == 3; in.sampleRate = rate; in.blockAlign = ba; haveFmt = true;
    } else if (std::memcmp(id, "data", 4) == 0) {
      if (!haveFmt) return fail(in, "data chunk before fmt");
      const uint64_t remaining = fileSize > body ? fileSize - body : 0; uint64_t bytes = csize;
      const bool streamingZero = csize == 0 && remaining > 0 && !(body + 4 <= size && isKnownChunk(d + body));
      if (streamingZero || csize == 0xFFFFFFFFu || bytes > remaining) bytes = remaining;
      bytes -= bytes % in.blockAlign;
      in.dataOffset = body; in.dataBytes = bytes; in.frames = bytes / in.blockAlign; in.ok = true; return in;
    } else if (std::memcmp(id, "LIST", 4) == 0 && body + 4 <= size && std::memcmp(d + body, "INFO", 4) == 0) {
      uint64_t sp = body + 4; const uint64_t end = std::min<uint64_t>(body + csize, size);
      while (sp + 8 <= end) {
        const uint32_t ssz = rd32(d + sp + 4); const uint64_t sb = sp + 8; const uint64_t avail = end > sb ? end - sb : 0; const size_t n = size_t(std::min<uint64_t>(ssz, avail));
        if (std::memcmp(d + sp, "INAM", 4) == 0) copyText(in.title, sizeof in.title, d + sb, n);
        else if (std::memcmp(d + sp, "IART", 4) == 0) copyText(in.artist, sizeof in.artist, d + sb, n);
        const uint64_t nsp = sb + ssz + (ssz & 1u); if (nsp <= sp) break; sp = nsp;
      }
    }
    const uint64_t next = body + csize + (csize & 1u);
    if (next <= pos) break;
    pos = next;
  }
  return fail(in, haveFmt ? "no data chunk found" : "no fmt chunk found");
}

// Converts `frames` frames starting at `raw` to interleaved stereo float in -1..1. Mono is copied to both channels.
// `raw` must hold at least frames * blockAlign bytes. NaN becomes 0; float input is limited to +-8.
inline size_t decode(const Info& in, const uint8_t* raw, size_t frames, float* out) {
  if (!in.ok || !raw || !out) return 0;
  for (size_t i = 0; i < frames; ++i) {
    float s[2] = {0, 0};
    for (uint16_t c = 0; c < in.channels; ++c) {
      const uint8_t* p = raw + i * in.blockAlign + size_t(c) * (in.bits / 8);
      float v;
      if (in.isFloat) { uint32_t u = detail::rd32(p); std::memcpy(&v, &u, 4); if (!(v == v)) v = 0.f; else if (v > 8.f) v = 8.f; else if (v < -8.f) v = -8.f; }
      else if (in.bits == 16) v = float(int16_t(detail::rd16(p))) * (1.0f / 32768.0f);
      else if (in.bits == 24) { int32_t x = int32_t(p[0] | p[1] << 8 | p[2] << 16); if (x & 0x800000) x |= int32_t(0xFF000000u); v = float(x) * (1.0f / 8388608.0f); }
      else v = float(double(int32_t(detail::rd32(p))) * (1.0 / 2147483648.0));
      s[c] = v;
    }
    out[2 * i] = s[0]; out[2 * i + 1] = in.channels == 1 ? s[0] : s[1];
  }
  return frames;
}

}  // namespace wav
}  // namespace zerog
