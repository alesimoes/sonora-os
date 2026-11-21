# SPDX-License-Identifier: GPL-3.0-or-later
"""A light multi-scale spectrogram discriminator (ADR-0324 section 2, step 4).

The distribution terms of the unpaired loss are averages; a discriminator is
the one term that can say "this does not sound like that rig" about a short
patch. After Wright et al. (2023, neural amp modelling with adversarial
loss) and the multi-scale discriminators of vocoder training (Kong 2020),
it looks at 24-frame log-mel patches of the loudness-normalised signal at
two time-frequency scales. LSGAN losses (least squares): a bounded,
smooth objective that suits a tiny critic.

It is deliberately small (a few thousand weights) and its weight in the
total is small: two different performances differ in notes, and a strong
critic would learn to tell the performances apart instead of the rigs.
"""
import functools
import math

import numpy as np
import torch
from torch import nn

N_FFT, HOP, N_MEL, PATCH = 1024, 256, 64, 24


@functools.lru_cache(maxsize=8)
def mel_matrix(rate):
    def hz_to_mel(f):
        return 2595.0 * math.log10(1.0 + f / 700.0)

    def mel_to_hz(m):
        return 700.0 * (10.0 ** (m / 2595.0) - 1.0)

    edges = mel_to_hz(np.linspace(hz_to_mel(60.0), hz_to_mel(min(14000.0, 0.45 * rate)), N_MEL + 2))
    freqs = np.arange(N_FFT // 2 + 1) * rate / N_FFT
    w = np.zeros((N_MEL, len(freqs)), dtype=np.float32)
    for i in range(N_MEL):
        lo, c, hi = edges[i], edges[i + 1], edges[i + 2]
        w[i] = np.maximum(0.0, np.minimum((freqs - lo) / (c - lo), (hi - freqs) / (hi - c)))
    return torch.from_numpy(w)


def log_mel(x, rate):
    """[batch, time] -> [batch, N_MEL, frames] in dB of a loudness-normalised signal."""
    s = torch.stft(x, N_FFT, HOP, window=torch.hann_window(N_FFT), center=False, return_complex=True)
    p = s.real ** 2 + s.imag ** 2
    m = torch.einsum("mf,bft->bmt", mel_matrix(float(rate)), p)
    return 10.0 * torch.log10(m + 1e-10)


def crops(mel, count, gen):
    """`count` random PATCH-frame crops of a [batch, mel, frames] tensor -> [count, 1, mel, PATCH]."""
    b, _, t = mel.shape
    bi = torch.randint(0, b, (count,), generator=gen)
    ti = torch.randint(0, t - PATCH + 1, (count,), generator=gen)
    return torch.stack([mel[i, :, j:j + PATCH] for i, j in zip(bi.tolist(), ti.tolist())]).unsqueeze(1)


class Critic(nn.Module):
    def __init__(self):
        super().__init__()

        def block():
            return nn.Sequential(nn.Conv2d(1, 8, 3, 2, 1), nn.LeakyReLU(0.2), nn.Conv2d(8, 16, 3, 2, 1),
                                 nn.LeakyReLU(0.2), nn.Conv2d(16, 1, 3, 1, 1))

        self.scales = nn.ModuleList([block(), block()])

    def forward(self, patch):
        scores = []
        for i, net in enumerate(self.scales):
            p = patch if i == 0 else nn.functional.avg_pool2d(patch, 2)
            scores.append(net(p).mean(dim=(1, 2, 3)))
        return torch.stack(scores, 0).mean(0)


def critic_loss(critic, real, fake):
    return ((critic(real) - 1.0) ** 2).mean() + (critic(fake.detach()) ** 2).mean()


def generator_loss(critic, fake):
    return ((critic(fake) - 1.0) ** 2).mean()
