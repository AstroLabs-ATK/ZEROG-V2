// taiHEN config.txt editing for the ZERO-G Setup app: add plugin lines to the right section, never twice, move lines that were put
// in the wrong section (a .suprx under *KERNEL or a .skprx anywhere else is silently not loaded), and remove them again.
// Pure text in, text out: no file access, no Vita calls, tested on PC (tests/test_taiconfig.cpp).
// config.txt format (taiHEN): lines starting with '*' open a section (*KERNEL, *ALL, *main, *<TITLEID>); every other non-empty line that does
// not start with '#' is a module path loaded for that section. Plugins are listed by path; copying a plugin file "into" config.txt does
// nothing, the file goes into ur0:tai/ and its PATH goes into config.txt.
#pragma once
#include <string>
#include <vector>

namespace zerog {
namespace tai {

struct Entry { std::string section, path; };   // e.g. {"KERNEL", "ur0:tai/zgfx_kernel.skprx"}

struct Result {
  std::string text;                  // the new file contents
  int added = 0, moved = 0, removed = 0, already = 0;
  std::vector<std::string> notes;    // plain-language lines for the log / screen
};

namespace detail {
inline std::string trim(const std::string& s) {
  size_t a = 0, b = s.size(); while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) ++a; while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) --b; return s.substr(a, b - a);
}
inline std::vector<std::string> splitLines(const std::string& t) {
  std::vector<std::string> v; size_t i = 0;
  while (i <= t.size()) {
    size_t j = t.find('\n', i); const bool last = (j == std::string::npos); std::string ln = t.substr(i, last ? std::string::npos : j - i);
    if (!ln.empty() && ln.back() == '\r') ln.pop_back();   // the line ending is re-added by join() in the file's own style
    if (last) { if (i < t.size()) v.push_back(ln); break; }
    v.push_back(ln); i = j + 1;
  }
  return v;
}
inline std::string base(const std::string& p) { const size_t k = p.find_last_of("/:"); return k == std::string::npos ? p : p.substr(k + 1); }
inline bool endsWith(const std::string& s, const char* e) { const std::string x(e); return s.size() >= x.size() && s.compare(s.size() - x.size(), x.size(), x) == 0; }
inline bool isSection(const std::string& t) { return !t.empty() && t[0] == '*'; }
inline std::string sectionName(const std::string& t) { return trim(t.substr(1)); }
inline bool isModule(const std::string& t) { return !t.empty() && t[0] != '#' && t[0] != '*'; }
inline std::string join(const std::vector<std::string>& v, const std::string& eol) { std::string o; for (const auto& s : v) { o += s; o += eol; } return o; }
inline bool usesCrlf(const std::string& t) { size_t crlf = 0, lf = 0; for (size_t i = 0; i < t.size(); ++i) if (t[i] == '\n') { ++lf; if (i && t[i - 1] == '\r') ++crlf; } return lf > 0 && crlf * 2 >= lf; }
// Which section a module file belongs in by its extension: kernel plugins (.skprx) only load from *KERNEL, user plugins (.suprx) never do.
inline bool kernelFile(const std::string& p) { return endsWith(p, ".skprx"); }
}  // namespace detail

// Adds every entry to its section. A line for the same file in a section where it cannot work is removed ("moved").
inline Result install(const std::string& config, const std::vector<Entry>& entries) {
  using namespace detail;
  Result r; const std::string eol = usesCrlf(config) ? "\r\n" : "\n"; std::vector<std::string> lines = splitLines(config);
  for (const Entry& e : entries) {
    const std::string want = trim(e.path); bool present = false;
    // pass 1: find it, and drop copies in sections where the file type cannot load
    std::string cur; std::vector<std::string> out;
    for (const std::string& raw : lines) {
      const std::string t = trim(raw);
      if (isSection(t)) { cur = sectionName(t); out.push_back(raw); continue; }
      if (isModule(t) && base(t) == base(want)) {
        const bool kernelSec = (cur == "KERNEL");
        const bool wrong = kernelFile(want) ? !kernelSec : kernelSec;
        if (wrong) { ++r.moved; r.notes.push_back("moved " + base(want) + " out of *" + cur + " (it cannot load there)"); continue; }
        if (cur == e.section && t == want) { present = true; }
        else if (cur == e.section) { present = true; r.notes.push_back(base(want) + " is already listed in *" + cur + " as '" + t + "'"); }
      }
      out.push_back(raw);
    }
    lines.swap(out);
    if (present) { ++r.already; continue; }
    // pass 2: insert right after the section header, or create the section at the end
    bool placed = false;
    for (size_t i = 0; i < lines.size() && !placed; ++i) {
      const std::string t = trim(lines[i]);
      if (isSection(t) && sectionName(t) == e.section) { lines.insert(lines.begin() + long(i) + 1, want); placed = true; }
    }
    if (!placed) { if (!lines.empty() && !trim(lines.back()).empty()) lines.push_back(""); lines.push_back("*" + e.section); lines.push_back(want); r.notes.push_back("created section *" + e.section); }
    ++r.added; r.notes.push_back("added " + base(want) + " to *" + e.section);
  }
  r.text = join(lines, eol); return r;
}

// Removes every line naming one of these files, in any section. Section headers are left alone.
inline Result uninstall(const std::string& config, const std::vector<Entry>& entries) {
  using namespace detail;
  Result r; const std::string eol = usesCrlf(config) ? "\r\n" : "\n"; std::vector<std::string> out;
  for (const std::string& raw : splitLines(config)) {
    const std::string t = trim(raw); bool drop = false;
    if (isModule(t)) for (const Entry& e : entries) if (base(t) == base(trim(e.path))) { drop = true; break; }
    if (drop) { ++r.removed; r.notes.push_back("removed " + base(t)); } else out.push_back(raw);
  }
  r.text = join(out, eol); return r;
}

// Lists lines that can never load, without changing anything (for the "check" screen).
inline std::vector<std::string> problems(const std::string& config) {
  using namespace detail;
  std::vector<std::string> v; std::string cur;
  for (const std::string& raw : splitLines(config)) {
    const std::string t = trim(raw);
    if (isSection(t)) { cur = sectionName(t); continue; }
    if (!isModule(t)) continue;
    if (cur == "KERNEL" && !kernelFile(t)) v.push_back("*KERNEL lists a user plugin, which will not load: " + t);
    if (cur != "KERNEL" && kernelFile(t)) v.push_back("*" + cur + " lists a kernel plugin, which will not load: " + t);
    if (cur.empty()) v.push_back("a module line sits before any section: " + t);
  }
  return v;
}

}  // namespace tai
}  // namespace zerog
