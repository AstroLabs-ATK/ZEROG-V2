// Album cover lookup for ZERO-G PLAYER: given the files in a track's folder, pick the picture to show. Platform-free (tested on the PC).
// Order: a picture named like the track (song.wav -> song.jpg), then cover / folder / front / album / albumart, then the first .jpg or .jpeg
// in natural order. Names starting with "." (macOS "._cover.jpg" leftovers) are ignored. Matching ignores letter case.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include "library.h"

namespace zerog {
namespace cover {

inline std::string lower(std::string s) { for (char& c : s) c = lib::lowerc(c); return s; }
inline bool endsWith(const std::string& s, const char* suf) { const std::string t(suf); return s.size() >= t.size() && s.compare(s.size() - t.size(), t.size(), t) == 0; }
inline bool isJpeg(const std::string& name) { const std::string l = lower(name); return !l.empty() && l[0] != '.' && (endsWith(l, ".jpg") || endsWith(l, ".jpeg")); }
inline std::string fileOf(const std::string& path) { const size_t s = path.find_last_of("/\\"); return s == std::string::npos ? path : path.substr(s + 1); }
inline std::string dirOf(const std::string& path) { const size_t s = path.find_last_of("/\\"); return s == std::string::npos ? std::string() : path.substr(0, s); }
inline std::string stem(const std::string& name) { const size_t d = name.find_last_of('.'); return d == std::string::npos || d == 0 ? name : name.substr(0, d); }

// files = names (not paths) found in the track's folder. Returns the chosen name, or "" when there is no usable picture.
inline std::string pick(const std::vector<std::string>& files, const std::string& trackPath) {
  std::vector<std::string> jpgs; for (const std::string& f : files) if (isJpeg(f)) jpgs.push_back(f);
  if (jpgs.empty()) return std::string();
  std::sort(jpgs.begin(), jpgs.end(), [](const std::string& a, const std::string& b) { return lib::naturalLess(lower(a), lower(b)); });
  const std::string track = lower(stem(fileOf(trackPath)));
  for (const std::string& j : jpgs) if (lower(stem(j)) == track) return j;
  static const char* const kNames[] = {"cover", "folder", "front", "album", "albumart"};
  for (const char* n : kNames) for (const std::string& j : jpgs) if (lower(stem(j)) == n) return j;
  return jpgs.front();
}

// Reads width and height from the start-of-frame marker of a JPEG (no decoding). False if it is not a JPEG or the header is not in `d`.
inline bool jpegSize(const uint8_t* d, size_t n, int& w, int& h) {
  if (n < 4 || d[0] != 0xFF || d[1] != 0xD8) return false;
  size_t i = 2;
  while (i + 4 <= n) {
    if (d[i] != 0xFF) return false;
    while (i < n && d[i] == 0xFF) ++i;          // fill bytes
    if (i >= n) return false;
    const uint8_t m = d[i++];
    if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) continue;   // markers without a length
    if (m == 0xD9 || m == 0xDA) return false;                            // end of image / start of scan before any frame header
    if (i + 2 > n) return false;
    const size_t len = size_t(d[i]) << 8 | d[i + 1];
    if (len < 2) return false;
    const bool sof = (m >= 0xC0 && m <= 0xCF) && m != 0xC4 && m != 0xC8 && m != 0xCC;
    if (sof) { if (len < 8 || i + 7 > n) return false; h = int(d[i + 3]) << 8 | d[i + 4]; w = int(d[i + 5]) << 8 | d[i + 6]; return w > 0 && h > 0; }
    i += len;
  }
  return false;
}
// Decoding needs width x height x 4 bytes of memory and the GPU texture limit is 4096: refuse anything bigger than this.
constexpr int kMaxSide = 2048; constexpr long kMaxPixels = 4200000;
inline bool sizeOk(int w, int h) { return w >= 16 && h >= 16 && w <= kMaxSide && h <= kMaxSide && long(w) * long(h) <= kMaxPixels; }

}  // namespace cover
}  // namespace zerog
