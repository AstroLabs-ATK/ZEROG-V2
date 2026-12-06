// Reads the status file written by the VitaControl boot guard (vita/controller) and says what it means.
// Pure logic: the app passes in the file text, the current real-time clock and the uptime.
#pragma once
#include <string>

namespace zerog {
namespace plugin {

enum class State { Missing, Starting, Running, SafeFailedBoot, SafeDisabled, SafeNoGuard, StartFailed, Unknown };

struct Status {
  State state = State::Missing;
  bool thisBoot = false;       // written during the current boot
  bool tooEarly = false;       // not this boot, but the app started so soon after boot that the plugin may not have written yet
  bool clockUnknown = false;   // no usable clock stamp, cannot tell which boot wrote it
};

inline State parseState(const std::string& text) {
  const std::string w = text.substr(0, text.find('\n'));
  if (w == "ok") return State::Running;
  if (w == "starting" || w == "waiting") return State::Starting;
  if (w == "safe-failed-boot") return State::SafeFailedBoot;
  if (w == "safe-disabled") return State::SafeDisabled;
  if (w == "safe-no-guard") return State::SafeNoGuard;
  if (w == "start-failed") return State::StartFailed;
  return State::Unknown;
}

// "t=<microseconds>" on its own line; 0 if missing or malformed
inline unsigned long long parseStamp(const std::string& text) {
  size_t p = 0;
  while (p < text.size()) {
    size_t e = text.find('\n', p); if (e == std::string::npos) e = text.size();
    if (e - p > 2 && text[p] == 't' && text[p + 1] == '=') {
      unsigned long long v = 0; bool any = false;
      for (size_t i = p + 2; i < e; ++i) { if (text[i] < '0' || text[i] > '9') return 0; if (v > 1844674407370955160ULL) return 0; v = v * 10 + unsigned(text[i] - '0'); any = true; }
      return any ? v : 0;
    }
    p = e + 1;
  }
  return 0;
}

// nowUs: real-time clock in microseconds (same clock the plugin used), uptimeSec: seconds since boot
inline Status classify(const std::string& text, unsigned long long nowUs, double uptimeSec, double slackSec = 10.0) {
  Status s;
  if (text.empty()) { s.tooEarly = uptimeSec < 30.0; return s; }
  s.state = parseState(text);
  const unsigned long long t = parseStamp(text);
  if (t == 0 || nowUs == 0 || t > nowUs) { s.clockUnknown = true; return s; }
  const double ageSec = double(nowUs - t) / 1e6;
  s.thisBoot = ageSec <= uptimeSec + slackSec;
  s.tooEarly = !s.thisBoot && uptimeSec < 30.0;
  return s;
}

// One short line for a settings screen
inline std::string describe(const Status& s) {
  if (s.state == State::Missing) return s.tooEarly ? "Controller plugin: checking, try again 30 s after boot" : "Controller plugin: no status found (not installed, or never ran)";
  if (s.clockUnknown) return "Controller plugin: status found but the clock stamp is unusable";
  if (!s.thisBoot) return s.tooEarly ? "Controller plugin: checking, try again 30 s after boot" : "Controller plugin: did not run this boot (skipped with L, or removed)";
  switch (s.state) {
    case State::Running: return "Controller plugin: running";
    case State::Starting: return "Controller plugin: started, not confirmed yet";
    case State::SafeFailedBoot: return "Controller plugin: OFF after a failed start (delete vitacontrol_disabled to retry)";
    case State::SafeDisabled: return "Controller plugin: OFF (vitacontrol_disabled is present)";
    case State::SafeNoGuard: return "Controller plugin: OFF (could not write its guard flag)";
    case State::StartFailed: return "Controller plugin: could not start (modules not found)";
    default: return "Controller plugin: status file not understood";
  }
}

}  // namespace plugin
}  // namespace zerog
