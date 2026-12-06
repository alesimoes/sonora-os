"""LTAS of one decoded track in the Finisher's 24 ERB band grid.

Usage: ltas.py audio_file out.json
Band grid: plugins/native/tonaltrim/src/bands.cpp (ERB-number spaced centres,
30 Hz..16 kHz, 24 bands, triangular weights on ERB distance, 1 ERB spacing step
= neighbouring centre). Level of a band = weighted mean periodogram over its
bins, divided by the same weighted mean of a pink (1/f) density: dB re pink.
Shape = band dB minus its mean over band range (the Finisher's normalisation,
tools/gen_master_profiles.py / shape() in profile matching).
Pestana-style slope: log-log regression of the mean MAGNITUDE spectrum
(4096-pt Hann, mono L+R/2) over 100 Hz..10 kHz, bins linearly spaced.
"""
import json, math, subprocess, sys
sys.path.append("/home/alexandre/.local/lib/python3.14/site-packages")
import numpy as np

SR = 44100
N = 8192
N_PEST = 4096
KB = 24


def erb(hz): return 21.4 * np.log10(1 + 0.00437 * hz)


def inv(e): return (10 ** (e / 21.4) - 1) / 0.00437


def centres():
    e0, e1 = erb(30.0), erb(16000.0)
    c = inv(e0 + (e1 - e0) * np.arange(KB) / (KB - 1))
    c[0], c[-1] = 30.0, 16000.0
    return c


def decode(path):
    p = subprocess.run(['ffmpeg', '-v', 'error', '-i', path, '-f', 'f32le', '-ac', '2', '-ar', str(SR), '-'],
                       capture_output=True, timeout=120)
    x = np.frombuffer(p.stdout, dtype='<f4').astype(np.float64).reshape(-1, 2)
    return x


def mean_spectra(mono, n):
    w = np.hanning(n + 1)[:-1]
    hop = n // 2
    cnt = (len(mono) - n) // hop + 1
    idx = np.arange(n)[None, :] + hop * np.arange(cnt)[:, None]
    X = np.fft.rfft(mono[idx] * w, axis=1)
    P = (np.abs(X) ** 2).mean(axis=0) / (w ** 2).sum()
    M = np.abs(X).mean(axis=0) / np.sqrt((w ** 2).sum())
    return P, M


def band_db(P, n):
    df = SR / n
    f = np.arange(len(P)) * df
    c = centres()
    e = erb(c)
    sp = (e[-1] - e[0]) / (KB - 1)
    pink = 1.0 / np.maximum(f, 10.0)
    out = np.zeros(KB)
    ef = erb(f)
    for b in range(KB):
        w = 1 - np.abs(ef - e[b]) / sp
        w[0] = 0
        w = np.clip(w, 0, None)
        if w.sum() == 0:
            k = max(1, int(round(c[b] / df))); w = np.zeros_like(P); w[k] = 1
        out[b] = 10 * np.log10((w * P).sum() / (w * pink).sum() + 1e-30)
    return out


def regress(xs, ys):
    xs = np.log2(xs); xm, ym = xs.mean(), ys.mean()
    return float(((xs - xm) * (ys - ym)).sum() / ((xs - xm) ** 2).sum())


def main():
    x = decode(sys.argv[1])
    mono = x.mean(axis=1)
    side = (x[:, 0] - x[:, 1]) / 2
    # drop digital silence at the ends and anything under -70 dBFS in a 1 s window
    P, M = mean_spectra(mono, N)
    db = band_db(P, N)
    c = centres()
    shape = db - db[(c >= 40) & (c <= 16000)].mean()
    sel = (c >= 100) & (c <= 10000)
    slope_re_pink = regress(c[sel], db[sel])
    P4, M4 = mean_spectra(mono, N_PEST)
    f = np.arange(len(M4)) * SR / N_PEST
    s = (f >= 100) & (f <= 10000)
    pest = regress(f[s], 20 * np.log10(M4[s] + 1e-20)) / 6.0206  # dB/oct -> log-log slope
    Ps, _ = mean_spectra(side, N)
    side_db = band_db(Ps, N) - db
    rms = float(np.sqrt((mono ** 2).mean()))
    pk = float(np.abs(x).max())
    r = subprocess.run(['ffmpeg', '-nostats', '-i', sys.argv[1], '-af', 'ebur128', '-f', 'null', '-'],
                       capture_output=True, text=True, timeout=120)
    lufs = None
    for ln in r.stderr.splitlines()[-30:]:
        if ln.strip().startswith('I:'):
            lufs = float(ln.split()[1])
    json.dump(dict(band_hz=c.tolist(), db_re_pink=db.tolist(), shape=shape.tolist(),
                   slope_re_pink_db_oct=slope_re_pink, pestana_loglog_slope=pest,
                   side_minus_mid_db=side_db.tolist(), lufs=lufs,
                   rms_dbfs=20 * math.log10(rms + 1e-12), peak_dbfs=20 * math.log10(pk + 1e-12),
                   seconds=len(mono) / SR),
              open(sys.argv[2], 'w'))


main()
