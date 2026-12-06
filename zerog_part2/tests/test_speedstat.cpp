// Tests for include/zerog/speedstat.h (Speedcheck statistics and CSV)
#include <string>
#include <vector>
#include "harness.h"
#include "zerog/speedstat.h"
using namespace zerog::speed;

void run_speedstat() {
  {
    const Stat a = summarize({3, 1, 2}), b = summarize({4, 1, 3, 2}), e = summarize({});
    TRUE_("SP1", "speedstat", "median and range of odd and even sets; empty set has n=0",
          a.median == 2 && a.lo == 1 && a.hi == 3 && a.n == 3 && b.median == 2.5 && b.lo == 1 && b.hi == 4 && e.n == 0);
  }
  {
    const Stat base = summarize({20, 21, 22});
    TRUE_("SP2", "speedstat", "MB/s up with separate ranges is better; ms up is worse",
          compare(base, summarize({25, 26, 27}), true) == Better && compare(base, summarize({25, 26, 27}), false) == Worse &&
          compare(base, summarize({15, 16, 17}), true) == Worse);
    TRUE_("SP3", "speedstat", "overlapping ranges or a change under 3 % is 'no clear change', even if the median moved",
          compare(base, summarize({18, 23, 30}), true) == NoClearChange && compare(summarize({100, 100, 100}), summarize({102, 102, 102}), true) == NoClearChange);
    TRUE_("SP3b", "speedstat", "no baseline when either run is empty or zero",
          compare(Stat(), base, true) == NoBaseline && compare(summarize({0, 0, 0}), base, true) == NoBaseline);
    NEAR_("SP3c", "speedstat", "betterPercent is positive when ms goes down", betterPercent(summarize({10}), summarize({8}), false), 20.0, 1e-9, "%");
  }
  {
    zerog::speed::Row r; r.stamp = "20261205_105500"; r.label = "baseline"; r.dev = "ux0"; r.test = "seq_read"; r.unit = "MB/s"; r.stat = summarize({30.5, 31.25, 29.75});
    const std::string line = csvRow(r); zerog::speed::Row back;
    TRUE_("SP4", "speedstat", "CSV row round trip (also with a trailing CR)",
          parseCsvRow(line, back) && back.label == "baseline" && back.stat.median == 30.5 && back.stat.n == 3 && back.unit == "MB/s" && parseCsvRow(line + "\r", back) && back.unit == "MB/s");
    zerog::speed::Row bad = r; bad.label = "a,b";
    TRUE_("SP4b", "speedstat", "a comma in a field is refused; malformed lines are refused",
          csvRow(bad).empty() && !parseCsvRow("x,y", back) && !parseCsvRow("a,b,c,d,notnum,1,1,1,u", back));
    std::vector<zerog::speed::Row> rows(3, r); rows[0].stamp = "1"; rows[1].stamp = "2"; rows[1].label = "custom 1"; rows[2].stamp = "3";
    TRUE_("SP4c", "speedstat", "previous run is the newest earlier row with the same label, device and test",
          previousIndex(rows, "baseline", "ux0", "seq_read", "3") == 0 && previousIndex(rows, "custom 1", "ux0", "seq_read", "9") == 1 && previousIndex(rows, "baseline", "uma0", "seq_read", "3") == -1);
  }
}
