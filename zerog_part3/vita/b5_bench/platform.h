// Platform layer for the B5 bench: Vita (VitaSDK) or PC (for a sanity run). Every Vita call that can fail returns a code
// so main.cpp can skip that section and log why. VitaSDK names are from memory: a wrong one shows up as a build error.
#pragma once
#include <cstdio>
#include <cstdint>

struct Log {
  FILE* f = nullptr;
  int clock = 0, bus = 0, battery = -1;
  const char* variant = "O2";
};
extern Log gLog;

double nowSec();
int setClock(int mhz, int busMhz);    // returns the platform's result code (0 = ok)
int getClock();
int getBus();
int batteryPct();                     // -1 if unknown
int charging();                       // 1, 0, or -1 if unknown
void setFZ(bool on);
void mkdirs();
const char* dataDir();
void finish();

// Run two jobs at once on separate cores. Returns 0 or an error code; secs[] = each job's own time.
typedef void (*JobFn)(void*);
int runParallel(JobFn a, void* aa, JobFn b, void* bb, double secs[2]);
// Run one job on a new thread with high priority pinned to one core. Returns 0 or an error code.
int runPinned(JobFn a, void* aa, int core, bool highPriority);

// Audio out: 256-frame blocks, stereo int16, 48 kHz. open() returns >= 0 on success.
int audioOpen();
int audioWrite(int port, const int16_t* interleaved);   // blocks until the hardware takes it
void audioClose(int port);

// Fixed integer workload; time it to measure the real clock (user apps can be told a false clock).
double clockProbeSec();

// One CSV row (defined in main.cpp). worstMs < 0 means not measured.
void logRow(const char* test, int fz, const char* module, const char* input, double audioS, double cpuS, double checksum,
            double worstMs, const char* note);
