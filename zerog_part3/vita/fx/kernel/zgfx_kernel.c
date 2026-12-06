// ZERO-G FX kernel mailbox. It does exactly one thing: it holds the current effect settings and the latest status so that the
// in-game audio plugin (a user module in each game) and the settings app / quick menu (other processes) can talk to each other.
// It does NO audio work, hooks nothing, opens no files, touches no floating point and stores bytes only.
// If it fails to load, the effects simply stay off.
#include <psp2kern/kernel/modulemgr.h>
#include <psp2kern/kernel/sysmem.h>
#include <psp2kern/kernel/threadmgr.h>
#include <string.h>
#include "../shared/zgfx_api.h"

static SceUID g_mutex = -1;
static uint8_t g_params[ZGFX_PARAM_BYTES];
static uint32_t g_params_len = 0, g_seq = 0;
static uint8_t g_status[ZGFX_STATUS_BYTES];
static uint32_t g_status_len = 0;

int ZeroGFxGetVersion(void) { return ZGFX_API_VERSION; }

int ZeroGFxSetParams(const void *blob, uint32_t size) {
  uint8_t tmp[ZGFX_PARAM_BYTES];
  if (!blob || size < 16 || size > ZGFX_PARAM_BYTES) return -1;
  if (ksceKernelCopyFromUser(tmp, blob, size) < 0) return -2;
  if (ksceKernelLockMutex(g_mutex, 1, NULL) < 0) return -3;
  memcpy(g_params, tmp, size);
  g_params_len = size;
  g_seq++;
  ksceKernelUnlockMutex(g_mutex, 1);
  return 0;
}

// Never blocks the caller (it may be a game's audio thread): if the mailbox is busy the caller simply tries again next time.
int ZeroGFxGetParams(void *blob, uint32_t size, uint32_t *seq) {
  uint8_t tmp[ZGFX_PARAM_BYTES];
  uint32_t have, len, cur;
  if (!blob || !seq) return -1;
  if (ksceKernelCopyFromUser(&have, seq, sizeof have) < 0) return -2;
  if (ksceKernelTryLockMutex(g_mutex, 1) < 0) return 0;
  cur = g_seq;
  len = g_params_len;
  if (cur == have || len == 0) { ksceKernelUnlockMutex(g_mutex, 1); return 0; }
  if (size < len) { ksceKernelUnlockMutex(g_mutex, 1); return -3; }
  memcpy(tmp, g_params, len);
  ksceKernelUnlockMutex(g_mutex, 1);
  if (ksceKernelCopyToUser(blob, tmp, len) < 0) return -4;
  if (ksceKernelCopyToUser(seq, &cur, sizeof cur) < 0) return -5;
  return (int)len;
}

int ZeroGFxPostStatus(const void *blob, uint32_t size) {
  uint8_t tmp[ZGFX_STATUS_BYTES];
  if (!blob || size < 8 || size > ZGFX_STATUS_BYTES) return -1;
  if (ksceKernelCopyFromUser(tmp, blob, size) < 0) return -2;
  if (ksceKernelTryLockMutex(g_mutex, 1) < 0) return 0;   // dropping one status update is harmless
  memcpy(g_status, tmp, size);
  g_status_len = size;
  ksceKernelUnlockMutex(g_mutex, 1);
  return 0;
}

int ZeroGFxGetStatus(void *blob, uint32_t size) {
  uint8_t tmp[ZGFX_STATUS_BYTES];
  uint32_t len;
  if (!blob || size < 8) return -1;
  if (ksceKernelTryLockMutex(g_mutex, 1) < 0) return 0;
  len = g_status_len;
  if (len > size) len = size;
  memcpy(tmp, g_status, len);
  ksceKernelUnlockMutex(g_mutex, 1);
  if (len == 0) return 0;
  if (ksceKernelCopyToUser(blob, tmp, len) < 0) return -2;
  return (int)len;
}

void _start() __attribute__((weak, alias("module_start")));
int module_start(SceSize argc, const void *args) {
  (void)argc; (void)args;
  g_mutex = ksceKernelCreateMutex("zgfx_mailbox", 0, 0, NULL);
  if (g_mutex < 0) return SCE_KERNEL_START_FAILED;
  return SCE_KERNEL_START_SUCCESS;
}

int module_stop(SceSize argc, const void *args) {
  (void)argc; (void)args;
  if (g_mutex >= 0) { ksceKernelDeleteMutex(g_mutex); g_mutex = -1; }
  return SCE_KERNEL_STOP_SUCCESS;
}
