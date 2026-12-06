// Tests for include/zerog/pluginstatus.h
#include <string>
#include "harness.h"
#include "zerog/pluginstatus.h"
using namespace zerog::plugin;

static std::string file(const char* state, unsigned long long t) { return std::string(state) + "\ntext\nt=" + std::to_string(t) + "\n"; }

void run_pluginstatus() {
  const unsigned long long now = 5000000000000ULL;  // 5,000,000 s on the clock
  { const Status s = classify(file("ok", now - 40ull * 1000000), now, 300.0);
    TRUE_("PS1a", "pluginstatus", "ok written 40 s ago, 300 s into the boot: running this boot", s.state == State::Running && s.thisBoot && !s.tooEarly && describe(s) == "Controller plugin: running"); }
  { const Status s = classify(file("ok", now - 3600ull * 1000000), now, 300.0);
    TRUE_("PS1b", "pluginstatus", "ok written an hour ago, 300 s into the boot: the plugin did not run this boot", s.state == State::Running && !s.thisBoot && describe(s).find("did not run this boot") != std::string::npos); }
  { const Status s = classify(file("safe-failed-boot", now - 20ull * 1000000), now, 200.0);
    TRUE_("PS2a", "pluginstatus", "safe mode after a failed start is reported as OFF", s.state == State::SafeFailedBoot && s.thisBoot && describe(s).find("OFF after a failed start") != std::string::npos); }
  { const Status a = classify(file("safe-disabled", now - 1000000), now, 100.0), b = classify(file("safe-no-guard", now - 1000000), now, 100.0), c = classify(file("start-failed", now - 1000000), now, 100.0), d = classify(file("starting", now - 1000000), now, 100.0);
    TRUE_("PS2b", "pluginstatus", "the other states map to their own lines", a.state == State::SafeDisabled && b.state == State::SafeNoGuard && c.state == State::StartFailed && d.state == State::Starting && describe(a) != describe(b) && describe(b) != describe(c)); }
  { const Status s = classify("", now, 500.0);
    TRUE_("PS3a", "pluginstatus", "no file after a while: not installed or never ran", s.state == State::Missing && !s.tooEarly && describe(s).find("no status found") != std::string::npos); }
  { const Status s = classify("", now, 10.0);
    TRUE_("PS3b", "pluginstatus", "no file 10 s after boot: too early to say", s.tooEarly && describe(s).find("try again") != std::string::npos); }
  { const Status s = classify(file("ok", now - 3600ull * 1000000), now, 10.0);
    TRUE_("PS3c", "pluginstatus", "an old file 10 s after boot is not reported as bypassed yet", !s.thisBoot && s.tooEarly && describe(s).find("try again") != std::string::npos); }
  { const Status a = classify("ok\ntext\n", now, 300.0), b = classify("ok\ntext\nt=0\n", now, 300.0), c = classify(file("ok", now + 5000000), now, 300.0), d = classify("ok\ntext\nt=12abc\n", now, 300.0), e = classify(file("ok", 5), 0, 300.0);
    TRUE_("PS4a", "pluginstatus", "missing, zero, future, malformed stamps or no clock are 'unusable', never 'this boot'", a.clockUnknown && b.clockUnknown && c.clockUnknown && d.clockUnknown && e.clockUnknown && !a.thisBoot && !b.thisBoot && !c.thisBoot && !d.thisBoot && !e.thisBoot); }
  { const Status s = classify("banana\ntext\nt=" + std::to_string(now - 1000000) + "\n", now, 100.0);
    TRUE_("PS5a", "pluginstatus", "an unknown first word is Unknown and says so", s.state == State::Unknown && describe(s).find("not understood") != std::string::npos); }
  { const double up = 300.0; const Status in = classify(file("ok", now - (unsigned long long)((up + 9.0) * 1e6)), now, up), out = classify(file("ok", now - (unsigned long long)((up + 11.0) * 1e6)), now, up);
    TRUE_("PS6a", "pluginstatus", "the 10 s slack: 9 s past the boot start counts, 11 s does not", in.thisBoot && !out.thisBoot); }
  { const Status s = classify(std::string(5000, 'x'), now, 300.0); TRUE_("PS7a", "pluginstatus", "a huge garbage file does not crash and is not understood", s.state == State::Unknown && s.clockUnknown); }
  { const Status s = classify("ok\nt=99999999999999999999999999\n", now, 300.0); TRUE_("PS7b", "pluginstatus", "an overflowing stamp is rejected", s.clockUnknown); }
}
