// Library model for ZERO-G PLAYER: which .wav files exist, how they are grouped into the menu's columns, natural sorting,
// and the Recent list. No file access here; the app feeds it paths. Header-only, platform-free, tested on PC.
#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace zerog {
namespace lib {

constexpr int kMaxRecent = 30;

inline char lowerc(char c) { return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c; }
inline bool isWav(const std::string& name) {
  if (name.size() < 5) return false;
  const std::string e = name.substr(name.size() - 4); return lowerc(e[0]) == '.' && lowerc(e[1]) == 'w' && lowerc(e[2]) == 'a' && lowerc(e[3]) == 'v';
}
// First folder below `root` becomes the category; files directly in the root (or outside it) are "Loose".
inline std::string categoryOf(const std::string& root, const std::string& path) {
  std::string r = root; while (!r.empty() && (r.back() == '/' || r.back() == '\\')) r.pop_back();
  if (path.size() <= r.size() + 1 || path.compare(0, r.size(), r) != 0 || (path[r.size()] != '/' && path[r.size()] != '\\')) return "Loose";
  const std::string rest = path.substr(r.size() + 1); const size_t s = rest.find_first_of("/\\");
  return s == std::string::npos || s == 0 ? "Loose" : rest.substr(0, s);
}
// Case-insensitive natural order: "take2" before "take10".
inline bool naturalLess(const std::string& a, const std::string& b) {
  size_t i = 0, j = 0;
  while (i < a.size() && j < b.size()) {
    const bool da = a[i] >= '0' && a[i] <= '9', db = b[j] >= '0' && b[j] <= '9';
    if (da && db) {
      size_t i2 = i, j2 = j; while (i2 < a.size() && a[i2] == '0') ++i2; while (j2 < b.size() && b[j2] == '0') ++j2;
      size_t ie = i2, je = j2; while (ie < a.size() && a[ie] >= '0' && a[ie] <= '9') ++ie; while (je < b.size() && b[je] >= '0' && b[je] <= '9') ++je;
      const size_t la = ie - i2, lb = je - j2; if (la != lb) return la < lb;
      const int c = a.compare(i2, la, b, j2, lb); if (c != 0) return c < 0;
      i = ie; j = je; continue;
    }
    const char ca = lowerc(a[i]), cb = lowerc(b[j]); if (ca != cb) return ca < cb; ++i; ++j;
  }
  return (a.size() - i) < (b.size() - j);
}

struct Entry { std::string path, title, category; uint32_t seconds = 0; };

class Library {
 public:
  void setRoot(const std::string& root) { root_ = root; }
  int add(const std::string& path, const std::string& title, uint32_t seconds) {
    Entry e; e.path = path; e.title = title.empty() ? baseName(path) : title; e.seconds = seconds; e.category = categoryOf(root_, path); entries_.push_back(e); return int(entries_.size()) - 1;
  }
  // Builds the columns: Recent, All, then one per folder (sorted, "Loose" last). Call after the last add().
  void finalize() {
    names_.assign({"Recent", "All"}); items_.assign(2, {}); std::vector<std::string> folders; bool loose = false;
    for (const Entry& e : entries_) { if (e.category == "Loose") loose = true; else if (std::find(folders.begin(), folders.end(), e.category) == folders.end()) folders.push_back(e.category); }
    std::sort(folders.begin(), folders.end(), naturalLess); if (loose) folders.push_back("Loose");
    for (const std::string& f : folders) { names_.push_back(f); items_.push_back({}); }
    std::vector<int> all(entries_.size()); for (size_t i = 0; i < all.size(); ++i) all[i] = int(i);
    std::sort(all.begin(), all.end(), [&](int a, int b) { return naturalLess(entries_[size_t(a)].title, entries_[size_t(b)].title); });
    items_[1] = all; for (int i : all) { const std::string& c = entries_[size_t(i)].category; for (size_t k = 2; k < names_.size(); ++k) if (names_[k] == c) { items_[k].push_back(i); break; } }
    recent_.clear(); items_[0].clear();
  }
  int categoryCount() const { return int(names_.size()); }
  const std::string& categoryName(int c) const { static const std::string none; return c >= 0 && c < int(names_.size()) ? names_[size_t(c)] : none; }
  const std::vector<int>& items(int c) const { static const std::vector<int> none; return c >= 0 && c < int(items_.size()) ? items_[size_t(c)] : none; }
  const Entry& entry(int i) const { static const Entry none; return i >= 0 && i < int(entries_.size()) ? entries_[size_t(i)] : none; }
  int entryCount() const { return int(entries_.size()); }
  void touchRecent(int entryIndex) {
    if (entryIndex < 0 || entryIndex >= int(entries_.size()) || items_.empty()) return;
    recent_.erase(std::remove(recent_.begin(), recent_.end(), entryIndex), recent_.end()); recent_.insert(recent_.begin(), entryIndex);
    if (int(recent_.size()) > kMaxRecent) recent_.resize(size_t(kMaxRecent));
    items_[0] = recent_;
  }
  std::string recentText() const { std::string s; for (int i : recent_) s += entries_[size_t(i)].path + "\n"; return s; }
  void loadRecent(const std::string& text) {
    recent_.clear(); size_t p = 0;
    while (p <= text.size()) {
      size_t e = text.find_first_of("\r\n", p); if (e == std::string::npos) e = text.size();
      const std::string line = text.substr(p, e - p); p = e + 1;
      if (line.empty()) continue;
      for (size_t i = 0; i < entries_.size(); ++i) if (entries_[i].path == line) { if (std::find(recent_.begin(), recent_.end(), int(i)) == recent_.end() && int(recent_.size()) < kMaxRecent) recent_.push_back(int(i)); break; }
    }
    if (!items_.empty()) items_[0] = recent_;
  }
 private:
  static std::string baseName(const std::string& p) { const size_t s = p.find_last_of("/\\"); std::string b = s == std::string::npos ? p : p.substr(s + 1); if (isWav(b)) b.resize(b.size() - 4); return b; }
  std::string root_; std::vector<Entry> entries_; std::vector<std::string> names_; std::vector<std::vector<int>> items_; std::vector<int> recent_;
};

}  // namespace lib
}  // namespace zerog
