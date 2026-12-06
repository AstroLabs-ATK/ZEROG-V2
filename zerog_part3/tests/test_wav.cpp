// Tests for include/zerog/wav.h: parser, decoder, format LED mapping.
#include <cstring>
#include <string>
#include <vector>
#include "harness.h"
#include "zerog/wav.h"
using namespace zerog::wav;

static void p16(std::vector<uint8_t>& v, uint32_t x) { v.push_back(uint8_t(x)); v.push_back(uint8_t(x >> 8)); }
static void p32(std::vector<uint8_t>& v, uint32_t x) { p16(v, x & 0xFFFF); p16(v, x >> 16); }
static void tag(std::vector<uint8_t>& v, const char* t) { v.insert(v.end(), t, t + 4); }
struct Mk { uint16_t fmt = 1, ch = 2, bits = 16; uint32_t rate = 44100; bool ext = false; int64_t dataDecl = -1; std::vector<uint8_t> data; std::string listTitle, listArtist; bool listFirst = true; bool oddChunk = false; };
static std::vector<uint8_t> build(const Mk& m) {
  std::vector<uint8_t> v; tag(v, "RIFF"); p32(v, 0); tag(v, "WAVE");
  if (m.oddChunk) { tag(v, "junk"); p32(v, 3); v.push_back(1); v.push_back(2); v.push_back(3); v.push_back(0); }
  tag(v, "fmt "); p32(v, m.ext ? 40 : 16); p16(v, m.ext ? 0xFFFE : m.fmt); p16(v, m.ch); p32(v, m.rate); p32(v, m.rate * m.ch * m.bits / 8); p16(v, m.ch * m.bits / 8); p16(v, m.bits);
  if (m.ext) { p16(v, 22); p16(v, m.bits); p32(v, 3); p16(v, m.fmt); const uint8_t g[14] = {0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71}; v.insert(v.end(), g, g + 14); }
  if (m.listFirst && (!m.listTitle.empty() || !m.listArtist.empty())) {
    std::vector<uint8_t> l; tag(l, "INFO");
    if (!m.listTitle.empty()) { tag(l, "INAM"); p32(l, uint32_t(m.listTitle.size() + 1)); l.insert(l.end(), m.listTitle.begin(), m.listTitle.end()); l.push_back(0); if ((m.listTitle.size() + 1) & 1) l.push_back(0); }
    if (!m.listArtist.empty()) { tag(l, "IART"); p32(l, uint32_t(m.listArtist.size() + 1)); l.insert(l.end(), m.listArtist.begin(), m.listArtist.end()); l.push_back(0); if ((m.listArtist.size() + 1) & 1) l.push_back(0); }
    tag(v, "LIST"); p32(v, uint32_t(l.size())); v.insert(v.end(), l.begin(), l.end()); }
  tag(v, "data"); p32(v, m.dataDecl >= 0 ? uint32_t(m.dataDecl) : uint32_t(m.data.size())); v.insert(v.end(), m.data.begin(), m.data.end());
  const uint32_t riff = uint32_t(v.size() - 8); v[4] = uint8_t(riff); v[5] = uint8_t(riff >> 8); v[6] = uint8_t(riff >> 16); v[7] = uint8_t(riff >> 24); return v;
}
static Info parseAll(const std::vector<uint8_t>& v) { std::vector<uint8_t> exact(v); return parse(exact.data(), exact.size(), exact.size()); }

void run_wav() {
  // W1 decode: exact values per format
  { Mk m; m.bits = 16; m.ch = 2; p16(m.data, 32767); p16(m.data, 0x8000); p16(m.data, 0); p16(m.data, 16384); auto f = build(m); Info in = parseAll(f); float out[4] = {9, 9, 9, 9};
    size_t n = in.ok ? decode(in, f.data() + in.dataOffset, 2, out) : 0;
    TRUE_("W1a", "wav", "16-bit stereo parses (2 frames, 44.1 kHz) and decodes to +-1 scale", in.ok && in.frames == 2 && in.sampleRate == 44100 && n == 2 && std::fabs(out[0] - 32767.f / 32768.f) < 1e-7f && out[1] == -1.0f && out[2] == 0.f && std::fabs(out[3] - 0.5f) < 1e-7f); }
  { Mk m; m.bits = 24; m.ch = 1; m.rate = 96000; m.data = {0xFF, 0xFF, 0x7F, 0x00, 0x00, 0x80, 0x00, 0x00, 0x40}; auto f = build(m); Info in = parseAll(f); float out[6] = {};
    if (in.ok) decode(in, f.data() + in.dataOffset, 3, out);
    TRUE_("W1b", "wav", "24-bit mono decodes (full scale, negative full scale, half) and is duplicated to both channels", in.ok && in.frames == 3 && std::fabs(out[0] - 8388607.f / 8388608.f) < 1e-7f && out[0] == out[1] && out[2] == -1.0f && out[2] == out[3] && std::fabs(out[4] - 0.5f) < 1e-7f); }
  { Mk m; m.bits = 32; m.ch = 2; p32(m.data, 0x7FFFFFFFu); p32(m.data, 0x80000000u); auto f = build(m); Info in = parseAll(f); float out[2] = {};
    if (in.ok) decode(in, f.data() + in.dataOffset, 1, out);
    TRUE_("W1c", "wav", "32-bit PCM decodes to +-1 scale", in.ok && !in.isFloat && std::fabs(out[0] - 1.0f) < 1e-6f && out[1] == -1.0f); }
  { Mk m; m.fmt = 3; m.bits = 32; m.ch = 2; float s[4] = {0.5f, -0.25f, NAN, 100.f}; for (float x : s) { uint32_t u; std::memcpy(&u, &x, 4); p32(m.data, u); } auto f = build(m); Info in = parseAll(f); float out[4] = {};
    if (in.ok) decode(in, f.data() + in.dataOffset, 2, out);
    TRUE_("W1d", "wav", "32-bit float decodes; NaN becomes 0 and huge values are limited", in.ok && in.isFloat && out[0] == 0.5f && out[1] == -0.25f && out[2] == 0.f && out[3] <= 8.0f && std::isfinite(out[3])); }
  { Mk m; m.ext = true; m.fmt = 1; m.bits = 24; m.ch = 2; m.data.assign(12, 0); auto f = build(m); Info in = parseAll(f); Mk e; e.ext = true; e.fmt = 3; e.bits = 32; e.data.assign(8, 0); Info ie = parseAll(build(e));
    TRUE_("W1e", "wav", "WAVE_FORMAT_EXTENSIBLE is read for PCM 24-bit and float 32-bit", in.ok && in.bits == 24 && !in.isFloat && in.frames == 2 && ie.ok && ie.isFloat); }
  // W2 container oddities
  { Mk m; m.oddChunk = true; m.data.assign(8, 0); Info in = parseAll(build(m)); TRUE_("W2a", "wav", "an odd-sized chunk before fmt is skipped with its padding byte", in.ok && in.frames == 2); }
  { Mk m; m.dataDecl = 0xFFFFFFFFll; m.data.assign(40, 1); Info a = parseAll(build(m)); Mk n; n.dataDecl = 400000; n.data.assign(40, 1); Info b = parseAll(build(n)); Mk z; z.dataDecl = 0; z.data.assign(40, 1); Info c = parseAll(build(z));
    TRUE_("W2b", "wav", "data size 0xFFFFFFFF, too large, or 0 with audio after it are clamped to the bytes present", a.ok && a.frames == 10 && b.ok && b.frames == 10 && c.ok && c.frames == 10); }
  { Mk m; m.data.assign(4 * 10 + 3, 7); Info in = parseAll(build(m)); TRUE_("W2c", "wav", "a trailing partial frame is dropped", in.ok && in.frames == 10); }
  { Mk m; m.listTitle = "Night Drive"; m.listArtist = "Me"; m.data.assign(8, 0); Info in = parseAll(build(m)); TRUE_("W2d", "wav", "INFO title and artist are read", in.ok && std::string(in.title) == "Night Drive" && std::string(in.artist) == "Me"); }
  { Mk m; Info in = parseAll(build(m)); TRUE_("W2e", "wav", "a header-only file is ok with 0 frames", in.ok && in.frames == 0); }
  // W3 unsupported and broken
  { auto bad = [](Mk m) { m.data.assign(16, 0); Info i = parseAll(build(m)); return !i.ok && i.error[0] != 0; };
    Mk b8; b8.bits = 8; Mk f64; f64.fmt = 3; f64.bits = 64; Mk c3; c3.ch = 3; Mk ad; ad.fmt = 0x11; Mk r0; r0.rate = 0; Mk bits12; bits12.bits = 12;
    TRUE_("W3a", "wav", "8-bit, 64-bit float, 3 channels, ADPCM, rate 0 and 12-bit give an error message", bad(b8) && bad(f64) && bad(c3) && bad(ad) && bad(r0) && bad(bits12)); }
  { std::vector<uint8_t> rf = {'R', 'F', '6', '4', 0, 0, 0, 0, 'W', 'A', 'V', 'E'}; Info a = parseAll(rf); std::vector<uint8_t> junk(100, 0x55); Info b = parseAll(junk); Info c = parse(nullptr, 0, 0); std::vector<uint8_t> tiny = {'R', 'I', 'F', 'F'}; Info d = parseAll(tiny);
    TRUE_("W3b", "wav", "RF64, garbage, null and tiny buffers are refused with a reason", !a.ok && !b.ok && !c.ok && !d.ok && a.error[0] && b.error[0] && c.error[0] && d.error[0]); }
  { Mk m; m.data.assign(64, 3); auto base = build(m); uint32_t rng = 12345; bool safe = true; int accepted = 0;
    for (int t = 0; t < 3000; ++t) { std::vector<uint8_t> v(base); const int edits = 1 + t % 6; for (int e = 0; e < edits; ++e) { rng = rng * 1664525u + 1013904223u; v[rng % v.size()] = uint8_t(rng >> 24); }
      if (t % 7 == 0) v.resize(rng % v.size());
      if (v.empty()) continue;
      Info in = parse(v.data(), v.size(), v.size());
      if (in.ok) { ++accepted; if (in.dataOffset + in.dataBytes > v.size()) safe = false; std::vector<float> out(in.frames * 2 + 2); if (in.frames) decode(in, v.data() + in.dataOffset, size_t(in.frames), out.data()); } }
    TRUE_("W3c", "wav", "3000 randomly corrupted or truncated headers: never read past the buffer, accepted data stays inside the file (ASan checks the rest)", safe); INFO_("W3c2", "wav", "corrupted headers still accepted", accepted, "count"); }
  // W4 LED mapping
  { auto r = [](uint32_t rate) { return ledColors(rate, 16, false).rate; };
    TRUE_("W4a", "wav", "rate LED: 44.1 and 48 kHz are citrine", r(44100) == LedCitrine && r(48000) == LedCitrine);
    TRUE_("W4b", "wav", "rate LED: 88.2 kHz up to 384 kHz and 768 kHz are moonstone", r(88200) == LedMoonstone && r(96000) == LedMoonstone && r(176400) == LedMoonstone && r(192000) == LedMoonstone && r(352800) == LedMoonstone && r(384000) == LedMoonstone && r(768000) == LedMoonstone);
    TRUE_("W4c", "wav", "rate LED: odd rates (22.05, 32, 64 kHz) and 0 are grey", r(22050) == LedGrey && r(32000) == LedGrey && r(64000) == LedGrey && r(0) == LedGrey);
    TRUE_("W4d", "wav", "depth LED: 16-bit citrine, 24-bit aquamarine, 32-bit PCM and 32-bit float moonstone", ledColors(44100, 16, false).depth == LedCitrine && ledColors(44100, 24, false).depth == LedAquamarine && ledColors(44100, 32, false).depth == LedMoonstone && ledColors(44100, 32, true).depth == LedMoonstone);
    TRUE_("W4e", "wav", "depth LED: unknown depths (8, 12, 64, 0) are grey", ledColors(44100, 8, false).depth == LedGrey && ledColors(44100, 12, false).depth == LedGrey && ledColors(44100, 64, true).depth == LedGrey && ledColors(44100, 0, false).depth == LedGrey);
    Info bad; bad.ok = false; LedPair off = ledFor(bad); Mk m; m.bits = 24; m.rate = 96000; m.data.assign(12, 0); Info good = parseAll(build(m)); LedPair lp = ledFor(good);
    TRUE_("W4f", "wav", "an unsupported file turns both LEDs off; a 24-bit/96 kHz file gives moonstone + aquamarine", off.rate == LedOff && off.depth == LedOff && lp.rate == LedMoonstone && lp.depth == LedAquamarine); }
}
