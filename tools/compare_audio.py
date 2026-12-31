#!/usr/bin/env python3
"""
compare_audio.py - confronto tra due registrazioni audio engine-sim.

Confronta un WAV di riferimento (render offline del simulatore originale)
con un WAV catturato dal bridge TORCS (o qualsiasi altra registrazione),
entrambi mono/stereo PCM. Stampa metriche di livello, picchi spettrali e
correlazione degli spettri medi.

Uso:
  python3 compare_audio.py riferimento.wav gioco.wav [--png confronto.png]

Non richiede librerie esterne oltre a numpy. Il PNG opzionale usa matplotlib.
"""

import sys
import wave

import numpy as np


def load_mono(path):
    with wave.open(path, "rb") as w:
        channels = w.getnchannels()
        sample_width = w.getsampwidth()
        sample_rate = w.getframerate()
        frames = w.getnframes()
        raw = w.readframes(frames)

    if sample_width == 2:
        data = np.frombuffer(raw, dtype=np.int16).astype(np.float64) / 32768.0
    elif sample_width == 1:
        data = (np.frombuffer(raw, dtype=np.uint8).astype(np.float64) - 128.0) / 128.0
    elif sample_width == 4:
        data = np.frombuffer(raw, dtype=np.int32).astype(np.float64) / 2147483648.0
    else:
        raise ValueError(f"formato PCM non supportato: {sample_width*8}-bit")

    if channels > 1:
        data = data.reshape(-1, channels).mean(axis=1)
    return sample_rate, data


def level_metrics(x):
    rms = float(np.sqrt(np.mean(x * x))) if len(x) else 0.0
    peak = float(np.max(np.abs(x))) if len(x) else 0.0
    clip = float(np.mean(np.abs(x) >= 0.999)) if len(x) else 0.0
    crest = peak / rms if rms > 1e-9 else float("inf")
    return {"rms": rms, "peak": peak, "clip_frac": clip, "crest_db": 20 * np.log10(crest) if crest > 0 else 0.0}


def average_spectrum(x, sample_rate, n_fft=4096):
    if len(x) < n_fft:
        n_fft = max(256, 1 << (len(x).bit_length() - 1))
    window = np.hanning(n_fft)
    hop = n_fft // 2
    acc = np.zeros(n_fft // 2 + 1)
    count = 0
    for start in range(0, max(1, len(x) - n_fft + 1), hop):
        frame = x[start:start + n_fft]
        if len(frame) < n_fft:
            frame = np.pad(frame, (0, n_fft - len(frame)))
        spectrum = np.abs(np.fft.rfft(frame * window))
        acc += spectrum
        count += 1
    if count:
        acc /= count
    freqs = np.fft.rfftfreq(n_fft, 1.0 / sample_rate)
    return freqs, acc


def dominant_peaks(freqs, mag, n=8, f_min=25.0, f_max=2400.0):
    mask = (freqs >= f_min) & (freqs <= f_max)
    f = freqs[mask]
    m = mag[mask]
    if len(m) == 0:
        return []
    # Picchi locali semplici, poi ordinati per ampiezza.
    peaks = []
    for i in range(2, len(m) - 2):
        if m[i] >= m[i - 1] and m[i] >= m[i + 1] and m[i] > m[i - 2] and m[i] > m[i + 2]:
            peaks.append((float(f[i]), float(m[i])))
    peaks.sort(key=lambda p: p[1], reverse=True)
    if not peaks:
        idx = np.argsort(m)[-n:][::-1]
        peaks = [(float(f[i]), float(m[i])) for i in idx]
    return peaks[:n]


def spectral_correlation(f1, m1, f2, m2):
    # Stessa risoluzione FFT e stesso sample rate -> assi identici; in caso
    # contrario interpola sul minimo denominatore comune.
    f_max = min(f1[-1], f2[-1], 4000.0)
    grid = np.linspace(20.0, f_max, 1024)
    a = np.interp(grid, f1, m1)
    b = np.interp(grid, f2, m2)
    la = np.log1p(a)
    lb = np.log1p(b)

    def corr(x, y):
        x = x - x.mean()
        y = y - y.mean()
        denom = np.sqrt(np.sum(x * x) * np.sum(y * y))
        return float(np.sum(x * y) / denom) if denom > 1e-12 else 0.0

    return corr(a, b), corr(la, lb)


def maybe_plot(path, ref, game, f1, s1, f2, s2):
    try:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
    except Exception:
        return False
    fig, ax = plt.subplots(2, 1, figsize=(12, 7))
    ax[0].plot(ref, lw=0.6, alpha=0.8, label="riferimento engine-sim")
    ax[0].plot(game, lw=0.6, alpha=0.7, label="TORCS bridge")
    ax[0].set_title("Forme d'onda")
    ax[0].legend(loc="upper right", fontsize=8)
    ax[1].semilogy(f1, s1 + 1e-6, label="riferimento")
    ax[1].semilogy(f2, s2 + 1e-6, alpha=0.8, label="TORCS")
    ax[1].set_xlim(0, 2400)
    ax[1].set_title("Spettro medio")
    ax[1].legend(fontsize=8)
    fig.tight_layout()
    fig.savefig(path, dpi=110)
    return True


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    ref_path, game_path = argv[1], argv[2]
    png_path = None
    if "--png" in argv:
        png_path = argv[argv.index("--png") + 1]

    sr1, ref = load_mono(ref_path)
    sr2, game = load_mono(game_path)
    if sr1 != sr2:
        print(f"ATTENZIONE: sample rate diversi ({sr1} vs {sr2}); confronto spettri approssimato")

    m1 = level_metrics(ref)
    m2 = level_metrics(game)
    f1, s1 = average_spectrum(ref, sr1)
    f2, s2 = average_spectrum(game, sr2)
    p1 = dominant_peaks(f1, s1)
    p2 = dominant_peaks(f2, s2)
    c_lin, c_log = spectral_correlation(f1, s1, f2, s2)

    print("=" * 72)
    print(f"RIFERIMENTO : {ref_path}")
    print(f"  durata {len(ref)/sr1:6.2f}s  RMS {m1['rms']:.4f}  peak {m1['peak']:.3f}"
          f"  clip {100*m1['clip_frac']:.2f}%  crest {m1['crest_db']:.1f} dB")
    print("  picchi (Hz):", ", ".join(f"{f:.1f}" for f, _ in p1[:6]))
    print(f"GIOCO/TORCS : {game_path}")
    print(f"  durata {len(game)/sr2:6.2f}s  RMS {m2['rms']:.4f}  peak {m2['peak']:.3f}"
          f"  clip {100*m2['clip_frac']:.2f}%  crest {m2['crest_db']:.1f} dB")
    print("  picchi (Hz):", ", ".join(f"{f:.1f}" for f, _ in p2[:6]))
    print("-" * 72)
    print(f"Correlazione spettro  lineare: {c_lin:.3f}   log-spettro: {c_log:.3f}")
    print("  (1.0 = spettri identici; <0.5 = differenza marcata)")
    print("=" * 72)

    if png_path:
        ok = maybe_plot(png_path, ref, game, f1, s1, f2, s2)
        print(("PNG salvato: " + png_path) if ok else "matplotlib non disponibile, PNG non creato")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
