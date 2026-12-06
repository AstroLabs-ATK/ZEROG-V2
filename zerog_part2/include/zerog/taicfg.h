// taiHEN config.txt model for ZERO-G Boot Doctor: parse, analyse, fix one line, write back byte-for-byte.
//
// Format (taiHEN): one entry per line. "*NAME" starts a section (*KERNEL, *main = SceShell, *ALL = every app, or a title id),
// "#" starts a comment, anything else is a plugin path. taiHEN reads ux0:tai/config.txt if it exists and ignores ur0:tai/config.txt.
// Rules here never touch *KERNEL lines or henkaku lines, never delete a line (fixes comment it out), and keep every other byte.
#pragma once
#include <algorithm>
#include <cctype>
#include <functional>
#include <string>
#include <vector>

namespace zerog {
namespace taicfg {

struct Line { std::string text, eol; };   // eol is "\n", "\r\n" or "" (last line without newline)
struct Config { std::vector<Line> lines; };

inline Config parse(const std::string& b) {
  Config c; size_t i = 0;
  while (i < b.size()) {
    size_t j = b.find('\n', i);
    if (j == std::string::npos) { c.lines.push_back({b.substr(i), ""}); break; }
    const bool cr = j > i && b[j - 1] == '\r';
    c.lines.push_back({b.substr(i, j - i - (cr ? 1 : 0)), cr ? "\r\n" : "\n"});
    i = j + 1;
  }
  return c;
}
inline std::string serialize(const Config& c) { std::string s; for (const Line& l : c.lines) { s += l.text; s += l.eol; } return s; }

inline std::string trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && (s[a] == ' ' || s[a] == '\t')) ++a;
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t')) --b;
  return s.substr(a, b - a);
}
inline std::string lower(std::string s) { for (char& ch : s) ch = char(std::tolower((unsigned char)ch)); return s; }
inline bool endsWith(const std::string& s, const char* suf) { const std::string t(suf); return s.size() >= t.size() && s.compare(s.size() - t.size(), t.size(), t) == 0; }
inline bool isKernelSection(const std::string& sec) { return lower(sec) == "kernel"; }
inline bool isHenkaku(const std::string& path) { const std::string l = lower(path); return l.find("henkaku.s") != std::string::npos; }
inline std::string baseName(const std::string& p) { const size_t k = p.find_last_of("/:"); return k == std::string::npos ? p : p.substr(k + 1); }

enum Kind { WrongSection, MissingFile, Duplicate, HenkakuMissing, UserPluginInAll, OnUx0 };   // in order of importance
inline const char* kindText(Kind k) {
  switch (k) {
    case WrongSection: return "Plugin type does not match its section (.skprx belongs under *KERNEL, .suprx elsewhere)";
    case MissingFile: return "File not found: taiHEN tries to load it every time";
    case Duplicate: return "Listed twice in the same section: loaded twice";
    case HenkakuMissing: return "No henkaku plugin line found (left alone; check your HENkaku setup)";
    case UserPluginInAll: return "Loaded into every app and game (*ALL): adds launch time";
    case OnUx0: return "Plugin on ux0: (memory card); ur0: is usually faster at boot";
  }
  return "";
}

struct Finding { Kind kind; int line; std::string section, path; bool fixable; };

// exists(path) answers whether a file exists on the device (injected so the PC tests can fake it).
inline std::vector<Finding> analyze(const Config& c, const std::function<bool(const std::string&)>& exists) {
  std::vector<Finding> out; std::string sec; std::vector<std::string> seen; bool sawHenkaku = false;
  for (size_t i = 0; i < c.lines.size(); ++i) {
    const std::string t = trim(c.lines[i].text);
    if (t.empty() || t[0] == '#') continue;
    if (t[0] == '*') { sec = trim(t.substr(1)); seen.clear(); continue; }
    if (isHenkaku(t)) { sawHenkaku = true; continue; }   // never judged, never touched
    const bool kernel = isKernelSection(sec), sk = endsWith(lower(t), ".skprx"), su = endsWith(lower(t), ".suprx");
    const int ln = int(i);
    if (sec.empty()) { out.push_back({WrongSection, ln, sec, t, false}); continue; }   // a path before any section
    if ((sk && !kernel) || (su && kernel)) out.push_back({WrongSection, ln, sec, t, false});
    const std::string key = lower(t);
    if (std::find(seen.begin(), seen.end(), key) != seen.end()) { out.push_back({Duplicate, ln, sec, t, !kernel}); continue; }
    seen.push_back(key);
    if (!exists(t)) { out.push_back({MissingFile, ln, sec, t, !kernel}); continue; }
    if (su && lower(sec) == "all") out.push_back({UserPluginInAll, ln, sec, t, false});
    if (!kernel && lower(t).compare(0, 4, "ux0:") == 0) out.push_back({OnUx0, ln, sec, t, true});
  }
  if (!sawHenkaku) out.push_back({HenkakuMissing, -1, "", "", false});
  std::stable_sort(out.begin(), out.end(), [](const Finding& a, const Finding& b) { return int(a.kind) < int(b.kind); });
  return out;
}

constexpr const char* kCommentTag = "# zerog-doctor: ";

// Applies one fixable finding. Returns false (and changes nothing) if the finding is not fixable or the line no longer matches.
// For OnUx0, newPath receives the ur0: path the caller must copy the file to BEFORE writing the config.
inline bool applyFix(Config& c, const Finding& f, std::string& newPath) {
  newPath.clear();
  if (!f.fixable || f.line < 0 || size_t(f.line) >= c.lines.size()) return false;
  std::string& text = c.lines[size_t(f.line)].text;
  if (trim(text) != f.path || isHenkaku(f.path)) return false;
  if (f.kind == MissingFile || f.kind == Duplicate) { text = std::string(kCommentTag) + text; return true; }
  if (f.kind == OnUx0) {
    const size_t at = text.find(f.path); if (at == std::string::npos) return false;
    newPath = "ur0:tai/" + baseName(f.path);
    text = text.substr(0, at) + newPath + text.substr(at + f.path.size());
    return true;
  }
  return false;
}

// Which file taiHEN uses: 1 = ux0:tai/config.txt, 2 = ur0:tai/config.txt, 0 = none.
inline int liveConfig(bool ux0Exists, bool ur0Exists) { return ux0Exists ? 1 : (ur0Exists ? 2 : 0); }

// True when the plugin file (matched by file name, any folder) is listed under a *KERNEL section and not commented out.
inline bool kernelPluginListed(const Config& c, const std::string& fileName) {
  std::string sec; const std::string want = lower(fileName);
  for (const Line& l : c.lines) {
    const std::string t = trim(l.text);
    if (t.empty() || t[0] == '#') continue;
    if (t[0] == '*') { sec = trim(t.substr(1)); continue; }
    if (isKernelSection(sec) && lower(baseName(t)) == want) return true;
  }
  return false;
}

// Plugin count per section, in file order.
inline std::vector<int> sectionCounts(const Config& c, std::vector<std::string>& names) {
  names.clear(); std::vector<int> n;
  for (const Line& l : c.lines) {
    const std::string t = trim(l.text);
    if (t.empty() || t[0] == '#') continue;
    if (t[0] == '*') { names.push_back(trim(t.substr(1))); n.push_back(0); continue; }
    if (!n.empty()) ++n.back();
  }
  return n;
}

}  // namespace taicfg
}  // namespace zerog
