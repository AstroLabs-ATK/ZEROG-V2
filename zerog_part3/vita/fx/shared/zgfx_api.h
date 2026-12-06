// Shared between the kernel mailbox module, the in-game audio plugin, the quick-menu plugin and the settings app.
// The kernel module only stores bytes; the layout of the parameter blob is include/zerog/fxchain.h (fx::Params).
#pragma once
#include <stdint.h>

#define ZGFX_API_VERSION 1
#define ZGFX_PARAM_BYTES 256     /* upper bound for the parameter blob (fx::Params is 132 bytes) */
#define ZGFX_STATUS_BYTES 64
#define ZGFX_STATUS_MAGIC 0x5A475354u /* 'ZGST' */

typedef struct ZgfxStatusBlob {
  uint32_t magic, seq;
  uint32_t activePorts, shedLevel, blocks, late;
  float loadEma, loadWorst, predictedPct, peakDb, reductionDb, pad;
} ZgfxStatusBlob;

#ifdef __cplusplus
extern "C" {
#endif
/* Syscalls exported by zgfx_kernel.skprx (library ZeroGFxForUser). */
int ZeroGFxGetVersion(void);
int ZeroGFxSetParams(const void *blob, uint32_t size);          /* 0 on success */
int ZeroGFxGetParams(void *blob, uint32_t size, uint32_t *seq); /* length copied (> 0) if changed since *seq, 0 if unchanged, < 0 error */
int ZeroGFxPostStatus(const void *blob, uint32_t size);
int ZeroGFxGetStatus(void *blob, uint32_t size);
#ifdef __cplusplus
}
#endif
