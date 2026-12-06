// Combined report for the ZERO-G Test Suite: one text file that holds a header and the (tail of the) logs from every ZERO-G test and tool,
// so one file can be copied off the Vita and read. Plain stdio, no Vita calls, tested on PC (tests/test_report.cpp).
#pragma once
#include <cstdio>
#include <string>
#include <vector>

namespace zerog {
namespace report {

struct Src { std::string label, path; size_t maxBytes; };

// Reads at most maxBytes from the END of the file. Returns false if the file cannot be opened. *cut is set when the start was dropped.
inline bool readTail(const std::string& path, size_t maxBytes, std::string& out, bool* cut) {
  out.clear(); if (cut) *cut = false;
  FILE* f = std::fopen(path.c_str(), "rb"); if (!f) return false;
  std::fseek(f, 0, SEEK_END); const long n = std::ftell(f); if (n < 0) { std::fclose(f); return false; }
  long start = 0; if (size_t(n) > maxBytes) { start = n - long(maxBytes); if (cut) *cut = true; }
  std::fseek(f, start, SEEK_SET); out.resize(size_t(n - start)); const size_t got = out.empty() ? 0 : std::fread(&out[0], 1, out.size(), f); out.resize(got); std::fclose(f);
  if (cut && *cut) { const size_t nl = out.find('\n'); if (nl != std::string::npos) out.erase(0, nl + 1); }   // start on a whole line
  return true;
}

inline std::string build(const std::string& header, const std::vector<Src>& srcs, std::vector<std::string>* summary = nullptr) {
  std::string o = header; if (!o.empty() && o.back() != '\n') o += '\n';
  for (const Src& s : srcs) {
    std::string t; bool cut = false; const bool ok = readTail(s.path, s.maxBytes, t, &cut);
    o += "\n==================== " + s.label + "  (" + s.path + ")\n";
    if (!ok) { o += "[not present]\n"; if (summary) summary->push_back(s.label + ": not present"); continue; }
    if (cut) o += "[older lines cut: showing the last " + std::to_string(t.size()) + " bytes]\n";
    o += t; if (!t.empty() && t.back() != '\n') o += '\n';
    if (summary) summary->push_back(s.label + ": " + std::to_string(t.size()) + " bytes" + (cut ? " (tail)" : ""));
  }
  return o;
}

inline bool writeFile(const std::string& path, const std::string& data) {
  FILE* f = std::fopen(path.c_str(), "wb"); if (!f) return false;
  const size_t n = std::fwrite(data.data(), 1, data.size(), f); std::fclose(f); return n == data.size();
}

}  // namespace report
}  // namespace zerog
