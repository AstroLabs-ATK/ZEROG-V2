// Tests for include/zerog/library.h and include/zerog/xmb.h
#include <string>
#include <vector>
#include "harness.h"
#include "zerog/library.h"
#include "zerog/xmb.h"
using namespace zerog;

void run_xmb() {
  TRUE_("L1a", "library", "isWav accepts .wav in any case and rejects other names", lib::isWav("a.wav") && lib::isWav("B.WAV") && lib::isWav("x.WaV") && !lib::isWav("a.mp3") && !lib::isWav(".wav") && !lib::isWav("wav") && !lib::isWav("a.wavx"));
  { const std::string root = "ux0:data/zerog_player";
    TRUE_("L1b", "library", "the first folder under the root is the category; loose files and outside paths are Loose", lib::categoryOf(root, root + "/Beats/a.wav") == "Beats" && lib::categoryOf(root, root + "/Demos/x/y/z.wav") == "Demos" && lib::categoryOf(root, root + "/a.wav") == "Loose" && lib::categoryOf(root + "/", root + "/Beats/a.wav") == "Beats" && lib::categoryOf(root, "ux0:other/Beats/a.wav") == "Loose" && lib::categoryOf(root, root) == "Loose" && lib::categoryOf(root, root + "//a.wav") == "Loose"); }
  TRUE_("L1c", "library", "natural order: take2 before take10, case-insensitive, leading zeros, ties by length", lib::naturalLess("take2", "take10") && !lib::naturalLess("take10", "take2") && lib::naturalLess("Apple", "banana") && lib::naturalLess("a02", "a10") && lib::naturalLess("a", "ab") && !lib::naturalLess("same", "SAME") && !lib::naturalLess("SAME", "same"));
  { lib::Library L; L.setRoot("r"); L.add("r/Beats/take10.wav", "take10", 100); L.add("r/Beats/take2.wav", "take2", 90); L.add("r/Demos/d1.wav", "", 60); L.add("r/loose.wav", "loose", 30); L.add("r/Published/x.wav", "x", 200); L.finalize();
    TRUE_("L2a", "library", "columns are Recent, All, folders sorted, Loose last", L.categoryCount() == 6 && L.categoryName(0) == "Recent" && L.categoryName(1) == "All" && L.categoryName(2) == "Beats" && L.categoryName(3) == "Demos" && L.categoryName(4) == "Published" && L.categoryName(5) == "Loose");
    TRUE_("L2b", "library", "rows are sorted naturally, an empty title falls back to the file name, All lists everything", L.entry(L.items(2)[0]).title == "take2" && L.entry(L.items(2)[1]).title == "take10" && L.entry(L.items(3)[0]).title == "d1" && int(L.items(1).size()) == 5);
    L.touchRecent(0); L.touchRecent(2); L.touchRecent(0); const std::string txt = L.recentText(); lib::Library M; M.setRoot("r"); M.add("r/Beats/take10.wav", "take10", 100); M.add("r/Beats/take2.wav", "take2", 90); M.add("r/Demos/d1.wav", "", 60); M.finalize(); M.loadRecent(txt + "r/gone.wav\n\n");
    TRUE_("L3a", "library", "Recent keeps unique entries newest first", L.items(0).size() == 2 && L.items(0)[0] == 0 && L.items(0)[1] == 2);
    TRUE_("L3b", "library", "Recent text round-trips and skips files that no longer exist", M.items(0).size() == 2 && M.entry(M.items(0)[0]).path == "r/Beats/take10.wav" && M.entry(M.items(0)[1]).path == "r/Demos/d1.wav"); }
  { lib::Library L; L.setRoot("r"); for (int i = 0; i < 50; ++i) L.add("r/A/f" + std::to_string(i) + ".wav", "", 1); L.finalize(); for (int i = 0; i < 50; ++i) L.touchRecent(i); L.touchRecent(-1); L.touchRecent(999);
    TRUE_("L3c", "library", "Recent never holds more than 30 and ignores bad indices", L.items(0).size() == size_t(lib::kMaxRecent) && L.items(0)[0] == 49); }
  { lib::Library E; E.finalize(); TRUE_("L4a", "library", "an empty library has Recent and All, both empty, and bad lookups are safe", E.categoryCount() == 2 && E.items(0).empty() && E.items(1).empty() && E.items(9).empty() && E.categoryName(-1).empty() && E.entry(3).path.empty()); }
  // menu
  { xmb::Menu m; m.setColumns({0, 5, 3, 8}); m.select(1, 0); for (int i = 0; i < 3; ++i) m.step(0.016f, 0, 1); const int r1 = m.row(); m.step(0.016f, 1, 0); m.step(0.016f, 0, 1); m.step(0.016f, -1, 0);
    TRUE_("M1a", "xmb", "each column remembers its own row", r1 == 3 && m.col() == 1 && m.row() == 3 && m.rowOf(2) == 1);
    m.select(0, 0); const bool empty = m.row() == -1; m.step(0.016f, 0, 1); m.step(0.016f, 0, -1); TRUE_("M1b", "xmb", "an empty column is selectable, shows no row and ignores up/down", empty && m.row() == -1);
    for (int i = 0; i < 20; ++i) { m.step(0.016f, 1, 0); m.step(0.016f, 0, 1); } for (int i = 0; i < 20; ++i) { m.step(0.016f, -1, 0); m.step(0.016f, 0, -1); }
    TRUE_("M1c", "xmb", "navigation stops at the edges of columns and rows", m.col() == 0 && m.row() == -1 && m.rowOf(3) == 7 && m.rowOf(1) == 3); }
  { xmb::Menu m; m.setColumns({4, 6}); m.step(0.016f, 1, 0); float maxOver = 0; const float tx = 1.f; for (int i = 0; i < 300; ++i) { m.step(0.016f, 0, 0); maxOver = std::max(maxOver, m.colPos() - tx); }
    TRUE_("M2a", "xmb", "the column spring settles on the new column within 5 s with no overshoot", std::fabs(m.colPos() - tx) < 0.001f && maxOver < 0.01f);
    bool ok = true; const float dts[] = {1e-6f, 0.001f, 0.016f, 0.1f, 1.f, 5.f, 1e9f, NAN, -1.f, INFINITY}; for (float dt : dts) { xmb::Menu q; q.setColumns({3, 3}); q.step(dt, 1, 1); for (int i = 0; i < 400; ++i) q.step(dt, 0, 0); ok = ok && std::isfinite(q.colPos()) && std::isfinite(q.rowPos()) && std::fabs(q.colPos()) < 10.f; }
    TRUE_("M2b", "xmb", "any frame time (1 microsecond .. 1e9 s, NaN, negative, infinite) keeps the springs finite", ok);
    xmb::Menu e; e.step(0.016f, 1, 1); TRUE_("M2c", "xmb", "a menu with no columns is safe", e.row() == -1 && e.columns() == 0); }
}
