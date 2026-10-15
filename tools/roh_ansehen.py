"""Rohaufnahme der Lampe (/api/roh) auswerten: Pegel, Übersteuerung, Spektrogramm.
   python3 roh_ansehen.py roh1.bin 2437 [bild.png]"""
import sys
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

datei, mitte = sys.argv[1], float(sys.argv[2])
bild = sys.argv[3] if len(sys.argv) > 3 else datei.replace(".bin", ".png")
w = np.fromfile(datei, dtype="<u4")
i = ((w << 22).astype(np.int32) >> 22).astype(np.int32)
q = ((w << 12).astype(np.int32) >> 22).astype(np.int32)
g = (w >> 20) & 127
x = (i - i.mean()) + 1j * (q - q.mean())
print(f"{len(w)} Proben  I {i.min()}..{i.max()} (Mittel {i.mean():.1f}, rms {i.std():.1f})  "
      f"Q {q.min()}..{q.max()} (Mittel {q.mean():.1f}, rms {q.std():.1f})  Verstärkung {sorted(set(g.tolist()))[:6]}")
print(f"übersteuert: {np.mean((np.abs(i) >= 511) | (np.abs(q) >= 511)) * 100:.2f} %")
N = 256
seg = len(x) // N
win = np.hanning(N)
S = np.array([np.fft.fftshift(np.fft.fft(x[s*N:(s+1)*N] * win)) for s in range(seg)])
P = 10 * np.log10(np.abs(S) ** 2 + 1e-9)
f = mitte + (np.arange(N) - N // 2) * 80 / N
boden = np.percentile(P[:, 40:216], 30) + 4.5
print(f"Boden ≈ {boden:.1f} dB, Spitze {P.max():.1f} dB (SNR {P.max()-boden:.1f})")
leistung = P[:, 40:216].max(axis=1) - boden
print("SNR-Spitze je Abschnitt:", " ".join(f"{v:.0f}" for v in leistung[:63]))
fig, ax = plt.subplots(2, 1, figsize=(11, 7), gridspec_kw={"height_ratios": [3, 1]})
ax[0].imshow(P - boden, aspect="auto", origin="lower", extent=[f[0], f[-1], 0, seg * N / 80], vmin=0, vmax=40, cmap="magma")
ax[0].set_ylabel("Zeit (µs)"); ax[0].set_title(f"{datei}: Mitte {mitte:.0f} MHz, SNR über Boden (dB)")
ax[1].plot(f, P.max(axis=0) - boden, lw=0.8, label="Spitze")
ax[1].plot(f, np.median(P, axis=0) - boden, lw=0.8, label="Median")
ax[1].set_xlabel("MHz"); ax[1].legend(); ax[1].grid(alpha=0.3)
for wl in range(1, 14):
    fc = 2407 + 5 * wl
    if f[0] < fc < f[-1]: ax[1].axvline(fc, color="g", alpha=0.2)
plt.tight_layout(); plt.savefig(bild, dpi=90)
print("Bild:", bild)
