// ZERO-G FX, in-game audio plugin (user module, loaded into each game under *main or the game's title id in taiHEN config.txt).
// Glue only: the routing logic lives in portmux.h (PC-tested). Never writes to the game's buffer; any failure forwards the original.
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/audioout.h>
#include <taihen.h>
#ifdef ZGUSB
#define ZG_PLUGIN_HEAP_BYTES (384 * 1024)   // + about 100 KB of USB rings and buffers
#else
#define ZG_PLUGIN_HEAP_BYTES (192 * 1024)
#endif
#include "../../common/plugin_rt.h"
#include "portmux.h"

extern "C" {
int ZeroGFxGetParams(void *blob, uint32_t size, uint32_t *seq);
int ZeroGFxPostStatus(const void *blob, uint32_t size);
#ifdef ZGUSB
int zgusbStart(void);
void zgusbStop(void);
void zgusbTee(const int16_t *stereo, int frames);
void zgusbMix(int16_t *stereo, int frames);
#endif
}

static_assert(SCE_AUDIO_OUT_PORT_TYPE_MAIN == zgfx::kTypeMain && SCE_AUDIO_OUT_PORT_TYPE_BGM == zgfx::kTypeBgm, "port type enum changed");
static_assert(SCE_AUDIO_OUT_MODE_MONO == zgfx::kModeMono && SCE_AUDIO_OUT_MODE_STEREO == zgfx::kModeStereo, "mode enum changed");

static constexpr uint32_t NID_LIB = 0x438BB957, NID_OPEN = 0x5BC341E4, NID_OUTPUT = 0x02DB3F5F, NID_RELEASE = 0x69E2E6B5, NID_SETCFG = 0xB8BA0D07;

// taiHEN's TAI_CONTINUE macro declares the target as `type(*)()`, which in C++ means "no arguments" and does not compile,
// so the same logic (call the next hook in the chain, else the original) is written here with real argument types.
template <class R, class... A>
static R taiNext(tai_hook_ref_t ref, A... a) {
  struct _tai_hook_user *cur = (struct _tai_hook_user *)ref, *next = (struct _tai_hook_user *)cur->next;
  using F = R (*)(A...);
  return next ? ((F)next->func)(a...) : ((F)cur->old)(a...);
}

alignas(16) static unsigned char g_muxMem[sizeof(zgfx::PortMux)];
static zgfx::PortMux& mux() { return *reinterpret_cast<zgfx::PortMux *>(g_muxMem); }   // built with placement new in module_start: static constructors do not run in this plugin
static tai_hook_ref_t r_open, r_output, r_release, r_setcfg;
static SceUID h_open = -1, h_output = -1, h_release = -1, h_setcfg = -1;

static uint64_t nowUs(void *) { return sceKernelGetProcessTimeWide(); }
static int getParams(void *, void *blob, uint32_t size, uint32_t *seq) { return ZeroGFxGetParams(blob, size, seq); }
static int postStatus(void *, const void *blob, uint32_t size) { return ZeroGFxPostStatus(blob, size); }
#ifdef ZGUSB
static void usbTee(void *, const int16_t *b, int n) { zgusbTee(b, n); }
static void usbMix(void *, int16_t *b, int n) { zgusbMix(b, n); }
#endif
static void fpEnter(void *, uint32_t *saved) {   // ARM VFP: set FZ (flush-to-zero, bit 24) so denormals cannot slow the DSP
  uint32_t r;
  __asm__ volatile("vmrs %0, fpscr" : "=r"(r));
  *saved = r;
  __asm__ volatile("vmsr fpscr, %0" : : "r"(r | (1u << 24)));
}
static void fpLeave(void *, uint32_t saved) { __asm__ volatile("vmsr fpscr, %0" : : "r"(saved)); }

static int hk_open(SceAudioOutPortType type, int len, int freq, SceAudioOutMode mode) {
  int port = taiNext<int, SceAudioOutPortType, int, int, SceAudioOutMode>(r_open, type, len, freq, mode);
  if (port >= 0) mux().onOpen(port, (int)type, len, freq, (int)mode);
  return port;
}
static int hk_output(int port, const void *buf) {
  return taiNext<int, int, const void *>(r_output, port, mux().onOutput(port, buf));
}
static int hk_release(int port) {
  mux().onRelease(port);
  return taiNext<int, int>(r_release, port);
}
static int hk_setcfg(int port, int len, int freq, SceAudioOutMode mode) {
  int r = taiNext<int, int, int, int, SceAudioOutMode>(r_setcfg, port, len, freq, mode);
  if (r >= 0) mux().onSetConfig(port, len, freq, (int)mode);   // -1 means "unchanged"
  return r;
}

extern "C" int module_start(SceSize, const void *) {
  // The kernel mailbox must be loaded first; if its syscalls are missing the plugin stays out of the game's way.
  new (g_muxMem) zgfx::PortMux();
  zgfx::Env e; e.nowUs = nowUs; e.getParams = getParams; e.postStatus = postStatus; e.fpEnter = fpEnter; e.fpLeave = fpLeave;
#ifdef ZGUSB
  e.usbTee = usbTee; e.usbMix = usbMix;
  zgusbStart();   // idle until a game plays audio with the USB bridge switch on; a failure here only disables the bridge
#endif
  mux().init(e);
  h_open = taiHookFunctionExport(&r_open, "SceAudio", NID_LIB, NID_OPEN, (const void *)hk_open);
  h_output = taiHookFunctionExport(&r_output, "SceAudio", NID_LIB, NID_OUTPUT, (const void *)hk_output);
  h_release = taiHookFunctionExport(&r_release, "SceAudio", NID_LIB, NID_RELEASE, (const void *)hk_release);
  h_setcfg = taiHookFunctionExport(&r_setcfg, "SceAudio", NID_LIB, NID_SETCFG, (const void *)hk_setcfg);
  return SCE_KERNEL_START_SUCCESS;
}
extern "C" int module_stop(SceSize, const void *) {
#ifdef ZGUSB
  zgusbStop();
#endif
  if (h_open >= 0) taiHookRelease(h_open, r_open);
  if (h_output >= 0) taiHookRelease(h_output, r_output);
  if (h_release >= 0) taiHookRelease(h_release, r_release);
  if (h_setcfg >= 0) taiHookRelease(h_setcfg, r_setcfg);
  return SCE_KERNEL_STOP_SUCCESS;
}
