// Vita glue for the ZERO-G USB bridge: the upstream psvita-usb-audio-midi client API behind the portable Bridge (zgusb_bridge.h),
// plus the worker thread. Compiled into zgfx_audio.suprx only when the upstream build is available (see vita/fx/CMakeLists.txt,
// -DZGUSB_UPSTREAM_BUILD=...). NEVER BUILT OR RUN YET.
//
// Things that can only be learned on hardware:
//  * whether sceKernelLoadStartModule() of the client .suprx is allowed from inside a retail game's process;
//  * whether the plugin's weak-linked client imports resolve after that late load;
//  * how a game reacts to losing/regaining MTP (the lease replaces MTP only while this bridge is Active).
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <new>
#include "psvita_usb_audio_midi.h"
#include "zgusb_bridge.h"

namespace {
using zerog::usb::Backend;
using zerog::usb::Bridge;

constexpr const char* kClientPath = "ur0:tai/psvita_usb_audio_midi_client.suprx";

struct VitaBackend : Backend {
  int load() override { return psvitaUsbAudioMidiClientLoad(kClientPath); }
  int apiVersion() override { return psvitaUsbAudioMidiGetApiVersion(); }
  int acquire() override { return psvitaUsbAudioMidiAcquire(PSVITA_USB_AUDIO_MIDI_ACQUIRE_REPLACE_MTP); }
  int release() override { return psvitaUsbAudioMidiRelease(); }
  int setOutput(bool on) override { return psvitaUsbAudioSetOutputEnabled(on ? 1 : 0); }
  int setInput(bool on) override { return psvitaUsbAudioSetInputEnabled(on ? 1 : 0); }
  int write10(const int16_t* d, uint32_t frames) override { return psvitaUsbAudioWriteMulti(d, frames, 48000, 10); }
  int inputRead(int16_t* s, uint32_t cap) override { return psvitaUsbAudioInputRead(s, cap); }
  uint64_t nowUs() override { return sceKernelGetProcessTimeWide(); }
};

alignas(16) unsigned char g_bridgeMem[sizeof(Bridge)];
alignas(8) unsigned char g_backendMem[sizeof(VitaBackend)];
Bridge* g_bridge = nullptr;
SceUID g_thread = -1;
volatile int g_stop = 0;

int workerMain(SceSize, void*) {
  while (!g_stop) {
    g_bridge->service();
    sceKernelDelayThread(3000);   // 3 ms: well inside the 128 ms prime and the 5.3 ms game block
  }
  g_bridge->shutdown();
  return 0;
}
}  // namespace

// Called from zgfx_audio's module_start. Allocates, then starts the idle worker (it touches nothing until the game plays audio).
extern "C" int zgusbStart(void) {
  VitaBackend* be = new (g_backendMem) VitaBackend();
  g_bridge = new (g_bridgeMem) Bridge();
  g_bridge->prepare(be);
  g_stop = 0;
  g_thread = sceKernelCreateThread("zgusb", workerMain, 0x10000100, 0x4000, 0, 0, nullptr);
  if (g_thread < 0) return g_thread;
  return sceKernelStartThread(g_thread, 0, nullptr);
}
extern "C" void zgusbStop(void) {
  if (g_thread < 0) return;
  g_stop = 1;
  sceKernelWaitThreadEnd(g_thread, nullptr, nullptr);   // worker calls shutdown(): releases USB, restores MTP
  sceKernelDeleteThread(g_thread);
  g_thread = -1;
}
// Audio thread hooks (see zgfx::Env::usbTee/usbMix): lock-free, never block.
extern "C" void zgusbTee(const int16_t* stereo, int frames) { if (g_bridge) g_bridge->tee.push(stereo, size_t(frames)); }
extern "C" void zgusbMix(int16_t* stereo, int frames) { if (g_bridge) g_bridge->inj.mixInto(stereo, size_t(frames)); }
