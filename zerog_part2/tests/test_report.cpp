// Tests for include/zerog/report.h using real temporary files.
#include <cstdlib>
#include <string>
#include "harness.h"
#include "zerog/report.h"
using namespace zerog;

static std::string tmpPath(const char* n) { const char* d = std::getenv("TMPDIR"); return std::string(d ? d : "/tmp") + "/zg_report_test_" + n; }

void run_report() {
  const std::string a = tmpPath("a.csv"), b = tmpPath("big.csv"), miss = tmpPath("missing.txt"), out = tmpPath("out.txt");
  std::remove(miss.c_str());
  report::writeFile(a, "row1\nrow2\n");
  std::string big; for (int i = 0; i < 5000; ++i) big += "line" + std::to_string(i) + "\n"; report::writeFile(b, big);
  std::vector<std::string> sum;
  const std::string txt = report::build("HEADER", {{"Small log", a, 1000}, {"Big log", b, 200}, {"Absent", miss, 100}}, &sum);
  TRUE_("RP1a", "report", "header comes first and small files are included whole", txt.rfind("HEADER", 0) == 0 && txt.find("row1\nrow2\n") != std::string::npos);
  TRUE_("RP1b", "report", "a missing file is listed as not present instead of failing", txt.find("[not present]") != std::string::npos && sum.size() == 3 && sum[2] == "Absent: not present");
  TRUE_("RP1c", "report", "a large file keeps its END and says the start was cut", txt.find("line4999\n") != std::string::npos && txt.find("line0\n") == std::string::npos && txt.find("[older lines cut") != std::string::npos);
  std::string t; bool cut = false; report::readTail(b, 200, t, &cut);
  TRUE_("RP2a", "report", "the tail starts on a whole line and is within the cap", t.rfind("line", 0) == 0 && t.size() <= 200 && cut);
  TRUE_("RP3a", "report", "the report can be written and read back identically", report::writeFile(out, txt) && [&] { std::string r; report::readTail(out, 1u << 20, r, nullptr); return r == txt; }());
  std::remove(a.c_str()); std::remove(b.c_str()); std::remove(out.c_str());
}
