// Rules for ZERO-G Storage Tidy: what may be offered for moving to the trash, and the trash's paths and manifest.
// Nothing here deletes anything. Protected places are never offered. Data folders of titles that are not found installed are
// offered but never pre-selected (they may belong to a cartridge or another memory device).
#pragma once
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace zerog {
namespace tidy {

// Vita-style title id: 4 uppercase letters then 5 digits (PCSE00120, NPXS10015). Homebrew ids that do not follow this
// pattern (VITASHELL, ZEROGSPD1) are deliberately not matched, so their data folders are never offered.
inline bool isTitleId(const std::string& s) {
  if (s.size() != 9) return false;
  for (int i = 0; i < 4; ++i) if (!std::isupper((unsigned char)s[size_t(i)])) return false;
  for (int i = 4; i < 9; ++i) if (!std::isdigit((unsigned char)s[size_t(i)])) return false;
  return true;
}

inline std::string lower(std::string s) { for (char& c : s) c = char(std::tolower((unsigned char)c)); return s; }
inline bool under(const std::string& path, const char* root) {   // path is root itself or inside it (case-insensitive)
  const std::string p = lower(path), r = lower(root);
  return p == r || (p.size() > r.size() && p.compare(0, r.size(), r) == 0 && p[r.size()] == '/');
}

inline bool isProtected(const std::string& path) {
  if (lower(path).compare(0, 4, "ux0:") != 0) return true;   // only the memory card's ux0: is ever touched
  static const char* kRoots[] = {"ux0:app", "ux0:patch", "ux0:addcont", "ux0:license", "ux0:user", "ux0:appmeta", "ux0:tai",
                                 "ux0:pspemu", "ux0:zerog_trash", "ux0:cache", "ux0:id.dat", "ux0:picture", "ux0:music", "ux0:video",
                                 "ux0:mms", "ux0:calendar", "ux0:iconlayout.ini", "ux0:data/zerog_speed", "ux0:data/zerog_doctor"};
  for (const char* r : kRoots) if (under(path, r)) return true;
  return false;
}

enum What { OrphanData, Installer, TempFile, EmptyDir, Large };
inline const char* whatText(What w) {
  switch (w) {
    case OrphanData: return "Data of a title not found installed (may belong to a cartridge or another card)";
    case Installer: return "Installer file (.vpk/.pkg) left after installing";
    case TempFile: return "Temporary file";
    case EmptyDir: return "Empty data folder";
    case Large: return "Large file (shown for you to judge; not offered)";
  }
  return "";
}

struct Entry { std::string path; uint64_t bytes = 0; bool isDir = false, emptyDir = false; };
struct Item { What what; std::string path; uint64_t bytes; bool preselect, offered; };

constexpr uint64_t kLargeBytes = 100ull * 1024 * 1024;
constexpr size_t kLargeMax = 20;

inline bool endsWithCi(const std::string& s, const char* suf) { const std::string a = lower(s), b = lower(suf); return a.size() >= b.size() && a.compare(a.size() - b.size(), b.size(), b) == 0; }
inline std::string parentOf(const std::string& p) { const size_t k = p.find_last_of('/'); if (k != std::string::npos) return p.substr(0, k); const size_t c = p.find(':'); return c == std::string::npos ? "" : p.substr(0, c + 1); }
inline std::string nameOf(const std::string& p) { const size_t k = p.find_last_of("/:"); return k == std::string::npos ? p : p.substr(k + 1); }

// files: every entry the app found (directories under ux0:data, files under ux0:downloads, ux0:download, ux0: root, ux0:temp, and large files anywhere).
// installedIds: title ids found on any device or the inserted cartridge.
inline std::vector<Item> classify(const std::vector<Entry>& files, const std::set<std::string>& installedIds) {
  std::vector<Item> out, large;
  for (const Entry& e : files) {
    if (isProtected(e.path)) continue;
    const std::string par = lower(parentOf(e.path)), name = nameOf(e.path);
    if (e.isDir && par == "ux0:data") {
      if (isTitleId(name) && !installedIds.count(name)) { out.push_back({OrphanData, e.path, e.bytes, false, true}); continue; }
      if (e.emptyDir) { out.push_back({EmptyDir, e.path, 0, false, true}); continue; }
      continue;
    }
    if (!e.isDir && (endsWithCi(e.path, ".vpk") || endsWithCi(e.path, ".pkg")) &&
        (par == "ux0:" || under(par, "ux0:downloads") || under(par, "ux0:download"))) { out.push_back({Installer, e.path, e.bytes, true, true}); continue; }
    if (!e.isDir && under(par, "ux0:temp")) { out.push_back({TempFile, e.path, e.bytes, true, true}); continue; }
    if (!e.isDir && e.bytes >= kLargeBytes) large.push_back({Large, e.path, e.bytes, false, false});
  }
  std::sort(large.begin(), large.end(), [](const Item& a, const Item& b) { return a.bytes > b.bytes; });
  if (large.size() > kLargeMax) large.resize(kLargeMax);
  out.insert(out.end(), large.begin(), large.end());
  return out;
}

// ux0:data/PCSE00001 -> ux0:zerog_trash/<stamp>/ux0/data/PCSE00001 (the original path is kept inside the trash folder).
inline std::string trashPath(const std::string& stamp, const std::string& path) {
  std::string p = path; const size_t c = p.find(':'); if (c != std::string::npos) p = p.substr(0, c) + "/" + p.substr(c + 1);
  while (!p.empty() && p.back() == '/') p.pop_back();
  return "ux0:zerog_trash/" + stamp + "/" + p;
}
inline std::string manifestLine(const std::string& src, const std::string& dst) { return src + "\t" + dst + "\n"; }
inline bool parseManifestLine(std::string line, std::string& src, std::string& dst) {
  while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
  const size_t t = line.find('\t'); if (t == std::string::npos || t == 0 || t + 1 >= line.size()) return false;
  src = line.substr(0, t); dst = line.substr(t + 1); return dst.find('\t') == std::string::npos;
}

}  // namespace tidy
}  // namespace zerog
