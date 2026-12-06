// Host test of the boot guard state machine (guard.h) with an in-memory file system.
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include "guard.h"

static std::map<std::string, std::string> fs;
static std::set<std::string> failWrites, failRemoves;
static bool xExists(const char *p) { return fs.count(p) > 0; }
static bool xWrite(const char *p, const char *t) { if (failWrites.count(p)) return false; fs[p] = t; return true; }
static bool xRemove(const char *p) { if (failRemoves.count(p)) return false; fs.erase(p); return true; }
static unsigned long long gClock = 1234567890123ULL;
static unsigned long long xClock() { return gClock; }
static const Guard::Io io = { xExists, xWrite, xRemove, xClock };

static int fails = 0, checks = 0;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static std::string firstWord(const char *path) { std::string t = fs[path]; return t.substr(0, t.find('\n')); }
static void reset() { fs.clear(); failWrites.clear(); failRemoves.clear(); }

int main()
{
    // 1. clean first boot: runs, pending flag set, confirmed later
    reset();
    CHECK(Guard::begin(io) == Guard::RUN, "first start runs");
    CHECK(fs.count(Guard::kPending) == 1, "pending flag written before hooks");
    CHECK(firstWord(Guard::kStatus) == "starting", "status 'starting', got '%s'", firstWord(Guard::kStatus).c_str());
    Guard::confirm(io);
    CHECK(fs.count(Guard::kPending) == 0, "pending cleared on confirm");
    CHECK(firstWord(Guard::kStatus) == "ok" && firstWord(Guard::kStatusCopy) == "ok", "status ok in both places");

    // 2. a normal second boot also runs
    CHECK(Guard::begin(io) == Guard::RUN, "second start runs");
    Guard::confirm(io);

    // 3. a start that never confirms (crash or hang): next boot switches off and stays off
    reset();
    CHECK(Guard::begin(io) == Guard::RUN, "start before the crash");
    // ... crash, no confirm ...
    CHECK(Guard::begin(io) == Guard::SAFE_FAILED_BOOT, "boot after the crash is safe mode");
    CHECK(fs.count(Guard::kDisabled) == 1 && fs.count(Guard::kPending) == 0, "disabled latched, pending cleared");
    CHECK(firstWord(Guard::kStatus) == "safe-failed-boot", "status says failed boot, got '%s'", firstWord(Guard::kStatus).c_str());
    CHECK(Guard::begin(io) == Guard::SAFE_DISABLED, "the boot after that stays disabled");
    CHECK(firstWord(Guard::kStatus) == "safe-disabled", "status says disabled");
    fs.erase(Guard::kDisabled);
    CHECK(Guard::begin(io) == Guard::RUN, "deleting the disabled flag re-enables it");

    // 4. failed boot, then a bypassed boot (plugin never runs, files untouched), then a normal boot: still caught
    reset();
    Guard::begin(io);                      // crash
    /* bypassed boot: nothing runs */
    CHECK(fs.count(Guard::kPending) == 1, "bypassed boot leaves the pending flag in place");
    CHECK(Guard::begin(io) == Guard::SAFE_FAILED_BOOT, "next normal boot after a bypass is caught");

    // 5. a clean failure to start (module not found) does not blame the next boot
    reset();
    Guard::begin(io);
    Guard::abort(io, "SceBt not found");
    CHECK(fs.count(Guard::kPending) == 0 && firstWord(Guard::kStatus) == "start-failed", "abort clears pending");
    CHECK(Guard::begin(io) == Guard::RUN, "start after a clean failure runs");

    // 6. cannot write the pending flag: fail closed
    reset(); failWrites.insert(Guard::kPending);
    CHECK(Guard::begin(io) == Guard::SAFE_NO_GUARD, "no pending flag, no hooks");
    CHECK(firstWord(Guard::kStatus) == "safe-no-guard", "status says no guard");

    // 7. cannot write the disabled latch: pending is kept so the next boot is still safe
    reset(); Guard::begin(io); failWrites.insert(Guard::kDisabled);
    CHECK(Guard::begin(io) == Guard::SAFE_FAILED_BOOT, "failed boot detected");
    CHECK(fs.count(Guard::kPending) == 1, "pending kept when the latch could not be written");
    CHECK(Guard::begin(io) == Guard::SAFE_FAILED_BOOT, "still safe on the following boot");

    // 8. confirm cannot clear the pending flag: status warns
    reset(); Guard::begin(io); failRemoves.insert(Guard::kPending); Guard::confirm(io);
    CHECK(fs[Guard::kStatus].find("could not be cleared") != std::string::npos, "warning in status");

    // 8b. the status carries the clock stamp, and it is the last line
    reset(); Guard::begin(io); gClock = 9876543210ULL; Guard::confirm(io);
    CHECK(fs[Guard::kStatusCopy] == "ok\nrunning\nt=9876543210\n", "status text is '%s'", fs[Guard::kStatusCopy].c_str());
    gClock = 0; Guard::publish(io, "ok", "x", false); CHECK(fs[Guard::kStatus] == "ok\nx\nt=0\n", "zero clock prints t=0");

    // 9. long text is truncated, not overflowed
    reset(); std::string longLine(1000, 'x'); Guard::publish(io, "ok", longLine.c_str(), true);
    CHECK(fs[Guard::kStatus].size() < 240, "status text bounded, size %zu", fs[Guard::kStatus].size());

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
