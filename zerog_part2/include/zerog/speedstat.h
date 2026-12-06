// Timing statistics for ZERO-G Speedcheck: summarise repeats, decide whether two runs really differ, and the results CSV.
// A change is only called "faster"/"slower" when the two runs' ranges (min..max over repeats) do not overlap AND the
// medians differ by at least 3 %. Anything less is "no clear change": run-to-run noise on the Vita is not measured yet.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace zerog {
namespace speed {

struct Stat { double median = 0, lo = 0, hi = 0; int n = 0; };

inline Stat summarize(std::vector<double> v) {
  Stat s; s.n = int(v.size()); if (v.empty()) return s;
  std::sort(v.begin(), v.end());
  const size_t m = v.size() / 2;
  s.median = (v.size() % 2) ? v[m] : 0.5 * (v[m - 1] + v[m]);
  s.lo = v.front(); s.hi = v.back();
  return s;
}

enum Change { NoBaseline, NoClearChange, Better, Worse };
inline const char* changeText(Change c) {
  switch (c) { case NoBaseline: return "first run"; case NoClearChange: return "no clear change"; case Better: return "better"; case Worse: return "worse"; }
  return "";
}
constexpr double kMinRelChange = 0.03;

inline Change compare(const Stat& before, const Stat& after, bool higherIsBetter) {
  if (before.n == 0 || after.n == 0 || before.median <= 0 || after.median <= 0) return NoBaseline;
  const bool overlap = after.lo <= before.hi && before.lo <= after.hi;
  const double rel = std::fabs(after.median - before.median) / before.median;
  if (overlap || rel < kMinRelChange) return NoClearChange;
  const bool up = after.median > before.median;
  return (up == higherIsBetter) ? Better : Worse;
}
// Percent change of the median, signed so that positive always means better.
inline double betterPercent(const Stat& before, const Stat& after, bool higherIsBetter) {
  if (before.median <= 0) return 0;
  const double r = (after.median - before.median) / before.median * 100.0;
  return higherIsBetter ? r : -r;
}

struct Row { std::string stamp, label, dev, test, unit; Stat stat; };

inline bool csvSafe(const std::string& s) { return s.find_first_of(",\"\r\n") == std::string::npos; }
// "stamp,label,dev,test,median,lo,hi,n,unit". Returns "" if any text field would break the CSV.
inline std::string csvRow(const Row& r) {
  if (!csvSafe(r.stamp) || !csvSafe(r.label) || !csvSafe(r.dev) || !csvSafe(r.test) || !csvSafe(r.unit)) return "";
  char num[96]; std::snprintf(num, sizeof num, "%.6g,%.6g,%.6g,%d", r.stat.median, r.stat.lo, r.stat.hi, r.stat.n);
  return r.stamp + "," + r.label + "," + r.dev + "," + r.test + "," + num + "," + r.unit;
}
inline bool parseCsvRow(const std::string& line, Row& r) {
  std::vector<std::string> f; size_t i = 0;
  for (;;) { const size_t j = line.find(',', i); f.push_back(line.substr(i, j == std::string::npos ? std::string::npos : j - i)); if (j == std::string::npos) break; i = j + 1; }
  if (f.size() != 9) return false;
  if (!f.back().empty() && f.back().back() == '\r') f.back().pop_back();
  char* e = nullptr; Row t; t.stamp = f[0]; t.label = f[1]; t.dev = f[2]; t.test = f[3]; t.unit = f[8];
  t.stat.median = std::strtod(f[4].c_str(), &e); if (e == f[4].c_str()) return false;
  t.stat.lo = std::strtod(f[5].c_str(), &e); if (e == f[5].c_str()) return false;
  t.stat.hi = std::strtod(f[6].c_str(), &e); if (e == f[6].c_str()) return false;
  t.stat.n = int(std::strtol(f[7].c_str(), &e, 10)); if (e == f[7].c_str()) return false;
  r = t; return true;
}

// The newest earlier row with the same label, device and test (rows are in file order, oldest first). Returns -1 if none.
inline int previousIndex(const std::vector<Row>& rows, const std::string& label, const std::string& dev, const std::string& test, const std::string& notStamp) {
  for (int i = int(rows.size()) - 1; i >= 0; --i) {
    const Row& r = rows[size_t(i)];
    if (r.label == label && r.dev == dev && r.test == test && r.stamp != notStamp) return i;
  }
  return -1;
}

}  // namespace speed
}  // namespace zerog
