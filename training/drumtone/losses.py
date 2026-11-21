# SPDX-License-Identifier: GPL-3.0-or-later
"""Per-hit losses for the Shape and Timbre fits (ADR-0326 §2; ADR-0324 step 4 re-aimed at drums).

Unpaired (modes S and M, no aligned truth): the hits processed from the
owner's track are compared with the reference's hits as *distributions* -
the mean over hits of the log-magnitude spectrogram at several resolutions,
the mean envelope in dB and the mean crest - so the fit asks for the same
character, never the same waveform. Paired (mode C: the same hits raw and
printed): ESR plus the multi-resolution log-magnitude distance, hit by hit.
Every hit is loudness-normalised first (RMS 1), so a gain error does not
look like a spectral one; level is the plugin's output control.
"""
import torch

RESOLUTIONS = ((256, 64), (1024, 256), (4096, 1024))   # n_fft, hop: click, body, fine low end
ENV_HOP = 96        # 2 ms at 48 kHz
LOG_EPS = 1e-3


def normalise(x):
    return x / (torch.sqrt((x * x).mean(dim=1, keepdim=True)) + 1e-9)


def log_mag(x, n_fft, hop):
    win = torch.hann_window(n_fft, dtype=x.dtype)
    s = torch.stft(x, n_fft, hop, window=win, return_complex=True, center=True)
    return torch.log(s.abs() + LOG_EPS)   # [B, F, frames]


def env_db(x):
    """RMS envelope in dB on a 2 ms hop and a 4 ms window."""
    p = torch.nn.functional.avg_pool1d((x * x).unsqueeze(1), 2 * ENV_HOP, ENV_HOP).squeeze(1)
    return 10.0 * torch.log10(p + 1e-10)


def crest_db(x):
    return 20.0 * torch.log10(x.abs().amax(dim=1) / (torch.sqrt((x * x).mean(dim=1)) + 1e-9) + 1e-9)


class RefStats:
    """What the reference hits say, computed once: mean log-spectrograms, envelope, crest."""

    def __init__(self, ref):
        with torch.no_grad():
            n = normalise(ref)
            self.spec = [log_mag(n, a, b).mean(dim=0) for a, b in RESOLUTIONS]
            self.env = env_db(n).mean(dim=0)
            self.crest = crest_db(n).mean()


def unpaired_loss(y, stats, w_env=0.02, w_crest=0.05):
    """The distance of processed owner hits `y` [B, T] to the reference distribution."""
    n = normalise(y)
    loss = 0.0
    for (a, b), ref in zip(RESOLUTIONS, stats.spec):
        loss = loss + (log_mag(n, a, b).mean(dim=0) - ref).abs().mean()
    env = env_db(n).mean(dim=0)
    weight = torch.ones_like(env)
    weight[:75] = 2.0                                  # the first 150 ms carry the attack and the body
    loss = loss + w_env * (weight * (env - stats.env).abs()).mean()
    return loss + w_crest * (crest_db(n).mean() - stats.crest).abs()


def paired_loss(y, target, w_esr=1.0):
    """Hit-by-hit: ESR on the waveform plus the multi-resolution log-magnitude distance."""
    ny, nt = normalise(y), normalise(target)
    esr = ((ny - nt) ** 2).sum(dim=1) / ((nt ** 2).sum(dim=1) + 1e-9)
    loss = w_esr * esr.mean()
    for a, b in RESOLUTIONS:
        loss = loss + (log_mag(ny, a, b) - log_mag(nt, a, b)).abs().mean()
    return loss


def anchor_loss(y, teacher):
    """Keeps the network near what Shape already made: the multi-resolution distance to the teacher."""
    ny, nt = normalise(y), normalise(teacher)
    return sum((log_mag(ny, a, b) - log_mag(nt, a, b)).abs().mean() for a, b in RESOLUTIONS)
