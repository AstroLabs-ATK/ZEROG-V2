"""Recompute the DSP numbers from the dumped samples with numpy (independent of the C++ FFT code).
Run `make test` first so out/*.f32 and out/*_metrics.txt exist."""
import numpy as np

def read_metrics(path):
    return {l.split()[0]: float(l.split()[1]) for l in open(path) if len(l.split()) == 2}

def alias_db(path, fund=768):
    x = np.fromfile(path, dtype=np.float32).astype(np.float64)
    P = np.abs(np.fft.rfft(x)) ** 2
    idx = np.arange(len(P))
    return 10 * np.log10(P[(idx >= 1) & (idx != fund)].sum() / P[fund])

m = read_metrics('out/alias_metrics.txt')
for tag, key in (('off', 'alias_off_db'), ('on', 'alias_on_db')):
    v = alias_db(f'out/alias_{tag}.f32')
    print(f'alias {tag:3}: C++ {m[key]:.3f} dB  numpy {v:.3f} dB  diff {abs(v - m[key]):.4f}')
x = np.fromfile('out/crusher_in.f32', dtype=np.float32).astype(np.float64)
y = np.fromfile('out/crusher_out8.f32', dtype=np.float32).astype(np.float64)
snr = 10 * np.log10((x ** 2).sum() / ((y - x) ** 2).sum())
c = read_metrics('out/crusher_metrics.txt')['snr_db']
print(f'crusher 8-bit SNR: C++ {c:.3f} dB  numpy {snr:.3f} dB  diff {abs(snr - c):.4f}')
