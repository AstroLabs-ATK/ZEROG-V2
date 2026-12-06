// Tests for include/zerog/cover.h: picture choice for a track's folder and the JPEG size reader.
#include "harness.h"
#include "zerog/cover.h"
using namespace zerog::cover;
static std::vector<uint8_t> jpegHeader(int w, int h, bool exifFirst, int sofMarker = 0xC0) {
  std::vector<uint8_t> d = {0xFF, 0xD8};
  if (exifFirst) { d.insert(d.end(), {0xFF, 0xE1, 0x00, 0x0A, 'E', 'x', 'i', 'f', 0, 0, 0, 0}); }
  d.insert(d.end(), {0xFF, 0xC4, 0x00, 0x04, 0x00, 0x00});   // a DHT segment first: its marker must not be taken for a frame header
  d.insert(d.end(), {0xFF, uint8_t(sofMarker), 0x00, 0x11, 8, uint8_t(h >> 8), uint8_t(h & 255), uint8_t(w >> 8), uint8_t(w & 255), 3, 1, 0x22, 0, 2, 0x11, 1, 3, 0x11, 1});
  return d;
}
void run_cover() {
  const std::string trk = "ux0:data/zerog_player/Album/02 Song.wav";
  TRUE_("CV1", "cover", "no picture in the folder gives an empty answer", pick({"01 A.wav", "notes.txt"}, trk).empty() && pick({}, trk).empty());
  TRUE_("CV2", "cover", "a picture named like the track wins over cover.jpg", pick({"cover.jpg", "02 Song.jpg", "a.jpg"}, trk) == "02 Song.jpg");
  TRUE_("CV3", "cover", "matching ignores case: Cover.JPG, FOLDER.jpeg", pick({"Zed.jpg", "Cover.JPG"}, trk) == "Cover.JPG" && pick({"x.jpg", "FOLDER.jpeg"}, trk) == "FOLDER.jpeg");
  TRUE_("CV4", "cover", "cover beats folder beats front beats album beats albumart", pick({"albumart.jpg", "album.jpg", "front.jpg", "folder.jpg", "cover.jpg"}, trk) == "cover.jpg" &&
        pick({"albumart.jpg", "album.jpg", "front.jpg", "folder.jpg"}, trk) == "folder.jpg" && pick({"albumart.jpg", "album.jpg", "front.jpg"}, trk) == "front.jpg" && pick({"albumart.jpg", "album.jpg"}, trk) == "album.jpg");
  TRUE_("CV5", "cover", "any other jpg is used in natural order (img2 before img10)", pick({"img10.jpg", "img2.jpg"}, trk) == "img2.jpg");
  TRUE_("CV6", "cover", "hidden ._ files and non-jpeg pictures are ignored", pick({"._cover.jpg", "cover.png", "cover.gif"}, trk).empty() && pick({"._cover.jpg", "b.jpg"}, trk) == "b.jpg");
  TRUE_("CV7", "cover", "a track with no folder part still works", pick({"song.jpg"}, "song.wav") == "song.jpg" && dirOf("song.wav").empty() && dirOf("a/b/c.wav") == "a/b");
  TRUE_("CV8", "cover", "a file called just .jpg or with dots in the name is handled", pick({".jpg"}, trk).empty() && pick({"my.cover.jpg"}, trk) == "my.cover.jpg");
  { int w = 0, h = 0; auto a = jpegHeader(1000, 750, false), b = jpegHeader(3000, 2000, true), c = jpegHeader(640, 480, true, 0xC2);
    TRUE_("CV9", "cover", "size is read from baseline and progressive headers, skipping other segments", jpegSize(a.data(), a.size(), w, h) && w == 1000 && h == 750 &&
          jpegSize(b.data(), b.size(), w, h) && w == 3000 && h == 2000 && jpegSize(c.data(), c.size(), w, h) && w == 640 && h == 480); }
  { int w = 7, h = 7; const uint8_t junk[] = {0x89, 'P', 'N', 'G', 0, 0, 0, 0}; const uint8_t shortHdr[] = {0xFF, 0xD8, 0xFF, 0xC0, 0x00}; auto cut = jpegHeader(100, 100, false); cut.resize(cut.size() - 12);
    TRUE_("CV10", "cover", "not a JPEG, a cut-off header and empty input are refused without reading past the end", !jpegSize(junk, sizeof junk, w, h) && !jpegSize(shortHdr, sizeof shortHdr, w, h) && !jpegSize(cut.data(), cut.size(), w, h) && !jpegSize(nullptr, 0, w, h) && w == 7); }
  { std::vector<uint8_t> z = jpegHeader(0, 0, false); int w, h; const bool zeroRefused = !jpegSize(z.data(), z.size(), w, h);
    // every truncation and 2000 random single-byte corruptions of a valid header must return without reading outside the buffer (run under ASan in CI-less checks)
    bool ok = true; unsigned r = 7; const auto good = jpegHeader(640, 480, true);
    for (size_t n = 0; n <= good.size(); ++n) { std::vector<uint8_t> t(good.begin(), good.begin() + long(n)); int a, b; jpegSize(t.data(), t.size(), a, b); }
    for (int k = 0; k < 2000; ++k) { r = r * 1664525u + 1013904223u; std::vector<uint8_t> t = good; t[(r >> 8) % t.size()] = uint8_t(r >> 24); int a = 0, b = 0; const bool got = jpegSize(t.data(), t.size(), a, b); ok = ok && (!got || (a > 0 && b > 0)); }
    TRUE_("CV11", "cover", "a zero-size header is refused; truncated and corrupted headers never read outside the buffer", zeroRefused && ok); }
  TRUE_("CV12", "cover", "size limits: 2048 side and 4.2 megapixels", sizeOk(1000, 1000) && sizeOk(2048, 2048) && !sizeOk(2049, 100) && !sizeOk(100, 2049) && !sizeOk(4000, 3000) && !sizeOk(8, 8) && !sizeOk(3000, 100));
}
