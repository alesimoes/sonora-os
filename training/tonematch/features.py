# SPDX-License-Identifier: GPL-3.0-or-later
"""Tone features, in torch, usable as a loss and as a score (ADR-0324 section 4).

One implementation serves both: with gradients it is the differentiable
feature loss of the unpaired fine-tune, under `torch.no_grad()` it is the
gate score. Every figure is taken on a loudness-normalised signal (gated RMS,
so the silence between notes does not set the level), because Tone Match
compares rigs, not volume knobs, and the export restores the level.

Features (all in dB unless said):
  ltas      long-term average spectrum in 1/12-octave bands, 100 Hz .. 12 kHz,
            over frames above the gate (distribution, not alignment: two
            different performances of one rig share it);
  harm      H2..H7 relative to H1 at each sustained, voiced frame, then
            averaged: the harmonic profile of the distortion;
  odd_even  mean(H3,H5,H7) - mean(H2,H4,H6);
  slope     how the harmonic level (mean of H2..H7 vs H1) rises with the
            frame level, per 10 dB: the level dependence of the distortion;
  crest     mean peak/RMS of 100 ms frames;
  fizz      6..12 kHz band level minus the 500..2000 Hz level;
  mfcc      cepstral coefficients 1..12 of the LTAS (orthonormal DCT-II),
            read as an RMS spectral shape distance in dB;
  decay     median envelope fall rate in dB/s (score only, not in the loss).

The fundamental per frame comes from a normalised autocorrelation on the
detached signal: it picks the frames, the harmonic magnitudes it then reads
are differentiable. A signal with too few sustained notes reports the
harmonic figures as invalid instead of inventing them.
"""
import functools
import math

import numpy as np
import torch

BAND_LO, BAND_HI = 100.0, 12000.0
HARMONICS = (2, 3, 4, 5, 6, 7)
TARGET_RMS = 0.1
GATE_DB = -40.0          # frames below this (re the loudest) do not set the level
MIN_SUSTAINS = 4         # voiced frames needed before a harmonic figure is trusted
# The loss looks at the spectrum at three resolutions (multi-resolution
# STFT, Yamamoto 2020 / NAM trainer), one octave-fraction each.
LOSS_SPECS = ((512, 3), (2048, 6), (4096, 12))


def gated_rms(x, rate, frame_s=0.05):
    n = max(1, int(rate * frame_s))
    t = x.shape[-1] // n
    if t == 0:
        return torch.sqrt(torch.mean(x ** 2) + 1e-18)
    p = (x[: t * n].reshape(t, n) ** 2).mean(1)
    keep = (p >= p.detach().max() * 10 ** (GATE_DB / 10)).to(p.dtype)
    return torch.sqrt((p * keep).sum() / keep.sum().clamp(min=1.0) + 1e-18)


def normalise(x, rate):
    return x / gated_rms(x, rate) * TARGET_RMS


@functools.lru_cache(maxsize=32)
def band_matrix(n_fft, rate, per_octave):
    """Triangular weights on a log-frequency axis, rows summing to one.

    A band narrower than a bin (low bands at a short FFT) takes the nearest
    bin, so every row is defined whatever the resolution.
    """
    freqs = np.arange(n_fft // 2 + 1) * rate / n_fft
    top = min(BAND_HI, 0.45 * rate)
    n_bands = int(math.floor(math.log2(top / BAND_LO) * per_octave)) + 1
    centres = BAND_LO * 2.0 ** (np.arange(n_bands) / per_octave)
    w = np.zeros((n_bands, len(freqs)), dtype=np.float64)
    half = 1.0 / per_octave
    with np.errstate(divide="ignore"):
        pos = np.log2(np.maximum(freqs, 1e-9))
    for i, c in enumerate(centres):
        w[i] = np.maximum(0.0, 1.0 - np.abs(pos - math.log2(c)) / half)
        if w[i].sum() <= 0.0:
            w[i, int(np.argmin(np.abs(freqs - c)))] = 1.0
    w /= w.sum(1, keepdims=True)
    return torch.from_numpy(w.astype(np.float32)), centres


def power_spec(x, n_fft, hop):
    if x.shape[-1] < n_fft:
        x = torch.nn.functional.pad(x, (0, n_fft - x.shape[-1]))
    s = torch.stft(x, n_fft, hop, window=torch.hann_window(n_fft), center=False, return_complex=True)
    return s.real ** 2 + s.imag ** 2  # [F, T]


def ltas_db(x, rate, n_fft, per_octave):
    p = power_spec(x, n_fft, n_fft // 4)
    e = p.sum(0)
    keep = (e >= e.detach().max() * 10 ** (GATE_DB / 10)).to(p.dtype)
    mean = (p * keep).sum(1) / keep.sum().clamp(min=1.0)
    w, _ = band_matrix(n_fft, float(rate), per_octave)
    return 10.0 * torch.log10(w @ mean + 1e-12)


def f0_frames(x, rate, n_fft, hop, fmin=70.0, fmax=1000.0, floor=0.45):
    """Per-frame fundamental (Hz) and a voiced flag, from a normalised autocorrelation (numpy, no grad)."""
    x = np.asarray(x, dtype=np.float64)
    if len(x) < n_fft:
        return np.zeros(0), np.zeros(0, dtype=bool)
    frames = np.lib.stride_tricks.sliding_window_view(x, n_fft)[::hop] * np.hanning(n_fft)
    spec = np.fft.rfft(frames, 2 * n_fft, axis=1)
    acf = np.fft.irfft(np.abs(spec) ** 2, axis=1)[:, :n_fft]
    acf = acf / (acf[:, :1] + 1e-12)
    lo, hi = int(rate / fmax), int(rate / fmin)
    seg = acf[:, lo:hi]
    k = np.argmax(seg, axis=1)
    peak = seg[np.arange(len(seg)), k]
    return rate / (lo + k), peak > floor


def _harmonic_table(x, rate, n_fft, hop):
    """[T, 7] harmonic dB (H1..H7 magnitudes), frame level dB, and the sustain mask."""
    f0, voiced = f0_frames(x.detach().cpu().numpy(), rate, n_fft, hop)
    if len(f0) == 0:
        return None
    s = torch.stft(x, n_fft, hop, window=torch.hann_window(n_fft), center=False, return_complex=True)
    mag = s.abs().transpose(0, 1)  # [T, F]
    t, nf = mag.shape
    frame_p = (mag ** 2).sum(1)
    loud = frame_p.detach() >= frame_p.detach().max() * 10 ** (GATE_DB / 10)
    mask = torch.from_numpy(voiced[:t]) & loud
    cols = []
    for k in range(1, 8):
        centre = np.round(f0[:t] * k / (rate / n_fft)).astype(np.int64)
        idx = np.stack([np.clip(centre + d, 0, nf - 1) for d in (-1, 0, 1)], axis=1)
        picked = torch.gather(mag, 1, torch.from_numpy(idx))
        cols.append(picked.max(1).values)
    h = 20.0 * torch.log10(torch.stack(cols, 1) + 1e-9)
    return h, 10.0 * torch.log10(frame_p + 1e-12), mask


def harmonic_features(x, rate, n_fft=4096, hop=1024):
    table = _harmonic_table(x, rate, n_fft, hop)
    zero = torch.zeros(len(HARMONICS))
    if table is None or int(table[2].sum()) < MIN_SUSTAINS:
        return {"valid": False, "harm": zero, "odd_even": torch.zeros(()), "slope": torch.zeros(())}
    h, level, mask = table
    rel = (h[:, 1:] - h[:, :1])[mask]  # H2..H7 re H1, [n, 6]
    harm = rel.mean(0)
    odd = rel[:, [1, 3, 5]].mean()   # H3, H5, H7
    even = rel[:, [0, 2, 4]].mean()  # H2, H4, H6
    lv = level[mask].detach()
    centred = lv - lv.mean()
    var = (centred ** 2).mean()
    if float(var) < 1.0:             # all frames at one level: no slope to read
        slope = torch.zeros(())
    else:
        y = rel.mean(1)
        slope = ((centred * (y - y.mean())).mean() / var) * 10.0
    return {"valid": True, "harm": harm, "odd_even": odd - even, "slope": slope}


def crest_db(x, rate, frame_s=0.1):
    n = max(1, int(rate * frame_s))
    t = x.shape[-1] // n
    fr = x[: t * n].reshape(t, n)
    rms = torch.sqrt((fr ** 2).mean(1) + 1e-18)
    keep = (rms.detach() >= rms.detach().max() * 10 ** (GATE_DB / 20)).to(rms.dtype)
    c = 20.0 * torch.log10(fr.abs().max(1).values / rms + 1e-9)
    return (c * keep).sum() / keep.sum().clamp(min=1.0)


def fizz_db(lt, centres):
    c = torch.from_numpy(np.asarray(centres, dtype=np.float32))
    hi = lt[c >= 6000.0].mean()
    mid = lt[(c >= 500.0) & (c <= 2000.0)].mean()
    return hi - mid


def mfcc_distance_vector(lt, count=12):
    n = lt.shape[0]
    k = torch.arange(n, dtype=torch.float32)
    m = torch.arange(1, count + 1, dtype=torch.float32).unsqueeze(1)
    basis = torch.cos(math.pi / n * (k + 0.5) * m) * math.sqrt(2.0 / n)  # orthonormal DCT-II rows 1..count
    return basis @ lt / math.sqrt(n)


def decay_db_per_s(x, rate, hop_s=0.01, span=5):
    with torch.no_grad():
        n = max(1, int(rate * hop_s))
        t = x.shape[-1] // n
        if t <= span + 1:
            return None
        e = 10.0 * torch.log10((x[: t * n].reshape(t, n) ** 2).mean(1) + 1e-12)
        slope = (e[span:] - e[:-span]) / (span * hop_s)
        ok = (slope < 0) & (e[:-span] > e.max() - 30.0)
        if int(ok.sum()) < 10:
            return None
        return float(-slope[ok].median())


def extract(x, rate, ltas_fft=8192, loss_specs=(), with_decay=True):
    """Feature bundle of a 1-D signal (any level; it is normalised here)."""
    x = normalise(x, rate)
    lt = ltas_db(x, rate, ltas_fft, 12)
    _, centres = band_matrix(ltas_fft, float(rate), 12)
    out = {"ltas": lt, "centres": centres, "mfcc": mfcc_distance_vector(lt),
           "crest": crest_db(x, rate), "fizz": fizz_db(lt, centres),
           "decay": decay_db_per_s(x, rate) if with_decay else None}
    out.update(harmonic_features(x, rate))
    out["ltas_multi"] = [ltas_db(x, rate, n, per_oct) for n, per_oct in loss_specs]
    return out
