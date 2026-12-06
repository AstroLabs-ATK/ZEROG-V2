// Platform layer for the M1 app: Vita (VitaSDK) or a PC stand-in so the whole app also runs on a desktop.
// VitaSDK names are from memory (not compiled in this workspace): a wrong one shows up as a CI build error.
#pragma once
#include <cstdint>

double nowSec();
int setClock(int mhz, int busMhz);   // platform result code (0 = ok)
int getClock();
int getBus();
int batteryPct();                    // -1 if unknown
int batteryTempRaw();                // raw value from the system (unit unverified: centi-degrees C expected), or -1
void setFZ(bool on);                 // flush-to-zero for the calling thread
const char* dataDir();
void mkdirs();
void finish();
void sleepMs(int ms);
double clockProbeSec();              // fixed integer workload: the real clock, because user apps can be told a false one

// Threads: start fn(arg) on one core (0..2) at high priority (audio) or normal priority; join waits for it.
typedef void (*ThreadFn)(void*);
struct Thread { int64_t h = -1; };
int threadStart(Thread& t, ThreadFn fn, void* arg, int core, bool highPriority);
void threadJoin(Thread& t);

// Audio out: stereo int16 at 48 kHz, `frames` per block (128..1024, multiple of 64 on the Vita). open() returns a port >= 0.
int audioOpen(int frames);
int audioWrite(int port, const int16_t* interleaved);   // blocks until the hardware takes the block
void audioClose(int port);

// Buttons (bit mask). Polling only; the Vita's analog sticks are not used.
enum : uint32_t {
  BtnCross = 1u << 0, BtnCircle = 1u << 1, BtnSquare = 1u << 2, BtnTriangle = 1u << 3, BtnL = 1u << 4, BtnR = 1u << 5,
  BtnStart = 1u << 6, BtnSelect = 1u << 7, BtnUp = 1u << 8, BtnDown = 1u << 9, BtnLeft = 1u << 10, BtnRight = 1u << 11
};
uint32_t buttons();

// Status screen. With no display library (or on a PC) these are no-ops and the app logs only.
bool uiInit();
void uiBegin();
void uiText(int x, int y, uint32_t rgba, const char* s);
void uiBar(int x, int y, int w, int h, float frac, uint32_t rgba);   // 0..1 filled bar with an outline
void uiEnd();
void uiShutdown();
