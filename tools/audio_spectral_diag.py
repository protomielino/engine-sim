#!/usr/bin/env python3
"""Diagnostica 'suono chiuso in accelerazione': analisi spettrale del PCM
registrato dal bridge TORCS durante le sgassate vs riferimento offline F136."""
import wave
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

BRIDGE = "/tmp/torcs_curve.wav"
OFFLINE = "/tmp/es_ferrari_6000.wav"
OUT = "/home/plinio/Documents/projects/engine-sim/build/audio-analysis/spectral_accel_vs_release.png"


def load(path):
    w = wave.open(path, "rb")
    sr = w.getframerate()
    x = np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16).astype(float) / 32768
    w.close()
    return sr, x


def frames(x, sr, win=4096, hop=2048):
    out = []
    for st in range(0, len(x) - win, hop):
        seg = x[st:st + win] * np.hanning(win)
        sp = np.abs(np.fft.rfft(seg)) + 1e-12
        fr = np.fft.rfftfreq(win, 1 / sr)
        rms = np.sqrt(np.mean(seg ** 2))
        centroid = (fr * sp).sum() / sp.sum()
        hi = sp[fr > 2500].sum() / sp[fr <= 2500].sum()
        out.append((st / sr, rms, centroid, hi, sp, fr))
    return out


sr, x = load(BRIDGE)
F = frames(x, sr)
t = np.array([f[0] for f in F]); rms = np.array([f[1] for f in F])
cen = np.array([f[2] for f in F]); hi = np.array([f[3] for f in F])

# Le sgassate sono gli eventi piu' forti: prendi il 20% finestre piu' forti
# come "accelerazione/WOT" e il 20% piu' deboli (ma non silenzio) come rilascio/minimo
order = np.argsort(rms)
weak_idx = order[: max(1, len(order) // 5)]
strong_idx = order[-max(1, len(order) // 5):]
# escludi finestre quasi silenziose dal gruppo weak
weak_idx = np.array([i for i in weak_idx if rms[i] > 0.01])

def avg_spectrum(idxs):
    S = np.mean([F[i][4] for i in idxs], axis=0)
    fr = F[idxs[0]][5]
    return fr, S / S.max()

fr_s, S_strong = avg_spectrum(strong_idx)
fr_w, S_weak = avg_spectrum(weak_idx)

print(f"BRIDGE {BRIDGE}: {len(x)/sr:.1f}s, {len(F)} finestre")
print(f"finestre forti (WOT): RMS medio {rms[strong_idx].mean():.3f}, "
      f"centroide {cen[strong_idx].mean():.0f} Hz, hi/lo {hi[strong_idx].mean():.3f}")
print(f"finestre deboli (rilascio/min): RMS medio {rms[weak_idx].mean():.3f}, "
      f"centroide {cen[weak_idx].mean():.0f} Hz, hi/lo {hi[weak_idx].mean():.3f}")
# correlazione livello vs luminosita'
c = np.corrcoef(rms, hi)[0, 1]
print(f"correlazione RMS vs rapporto alte freq: {c:+.2f} "
      f"(negativa = piu' forte => piu' scuro/chiuso)")

# riferimento offline
try:
    sr2, y = load(OFFLINE)
    F2 = frames(y, sr2)
    rms2 = np.array([f[1] for f in F2]); cen2 = np.array([f[2] for f in F2]); hi2 = np.array([f[3] for f in F2])
    mid = [i for i in range(len(F2)) if rms2[i] > np.median(rms2)]
    print(f"OFFLINE F136 6000: RMS {rms2[mid].mean():.3f}, centroide {cen2[mid].mean():.0f} Hz, hi/lo {hi2[mid].mean():.3f}")
    fr_o, S_o = avg_spectrum(mid)
except Exception as e:
    print("offline:", e); fr_o = S_o = None

fig, ax = plt.subplots(1, 2, figsize=(13, 5))
ax[0].semilogx(fr_s, 20*np.log10(S_strong + 1e-5), color="#d62728", label="bridge WOT/forte")
ax[0].semilogx(fr_w, 20*np.log10(S_weak + 1e-5), color="#1f77b4", label="bridge rilascio/debole")
if S_o is not None:
    ax[0].semilogx(fr_o, 20*np.log10(S_o + 1e-5), color="#2ca02c", alpha=.7, label="offline F136 6000")
ax[0].set_xlim(40, 16000); ax[0].set_ylim(-80, 5)
ax[0].set_xlabel("Hz"); ax[0].set_ylabel("Livello relativo (dB)")
ax[0].set_title("Risposta media: accelerazione vs rilascio")
ax[0].grid(alpha=.3, which="both"); ax[0].legend(fontsize=8)

ax[1].scatter(rms, hi, s=8, alpha=.4, c=cen, cmap="viridis")
ax[1].set_xlabel("RMS finestra"); ax[1].set_ylabel("energia >2.5k / <2.5k")
ax[1].set_title(f"Luminosita' vs livello (corr={c:+.2f})")
ax[1].grid(alpha=.3)
fig.tight_layout(); fig.savefig(OUT, dpi=110)
print("grafico:", OUT)
