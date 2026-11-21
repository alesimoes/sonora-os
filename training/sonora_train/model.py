# SPDX-License-Identifier: GPL-3.0-or-later
"""The LSTM of the NAM format, as common/dsp/neural/lstm.h runs it.

Architecture (the NAM trainer's "LSTM", MIT, github.com/sdatkinson/
neural-amp-modeler; ours is a re-implementation from the format):
num_layers stacked torch.nn.LSTM cells over one input channel, then a
linear head on the last layer's hidden state. The kernel's gate order is
PyTorch's (i, f, g, o); the file stores per layer W = [W_ih | W_hh]
([4H][in + H]), bias_ih + bias_hh, the initial h and c, and then the head.
The initial states are zero and not trained: the kernel prewarms them for
half a second of silence, which is the state a quiet input starts from.
"""
import numpy as np
import torch
from torch import nn


class NamLstm(nn.Module):
    def __init__(self, num_layers, hidden_size):
        super().__init__()
        self.num_layers = num_layers
        self.hidden_size = hidden_size
        self.lstm = nn.LSTM(1, hidden_size, num_layers, batch_first=True)
        self.head = nn.Linear(hidden_size, 1)

    def forward(self, x, state=None):
        """x: [batch, time] -> ([batch, time], state)."""
        y, state = self.lstm(x.unsqueeze(-1), state)
        return self.head(y).squeeze(-1), state

    def silent_state(self, rate, batch=1):
        """The state the kernel's prewarm reaches: int(0.5 rate) silent samples from zero."""
        h = torch.zeros(self.num_layers, batch, self.hidden_size)
        c = torch.zeros_like(h)
        n = max(1, int(0.5 * rate))
        with torch.no_grad():
            _, state = self.forward(torch.zeros(batch, n), (h, c))
        return state


def flatten_weights(model):
    """The flat list of floats a `.nam` carries, in lstm_weight_count()'s order."""
    parts = []
    for layer in range(model.num_layers):
        w_ih = getattr(model.lstm, f"weight_ih_l{layer}").detach().cpu().numpy()
        w_hh = getattr(model.lstm, f"weight_hh_l{layer}").detach().cpu().numpy()
        b = (getattr(model.lstm, f"bias_ih_l{layer}") + getattr(model.lstm, f"bias_hh_l{layer}")).detach().cpu().numpy()
        parts.append(np.concatenate([w_ih, w_hh], axis=1).reshape(-1))
        parts.append(b)
        parts.append(np.zeros(model.hidden_size, dtype=np.float32))  # initial h
        parts.append(np.zeros(model.hidden_size, dtype=np.float32))  # initial c
    parts.append(model.head.weight.detach().cpu().numpy().reshape(-1))
    parts.append(model.head.bias.detach().cpu().numpy().reshape(-1))
    return np.concatenate(parts).astype(np.float32)


def weight_count(num_layers, hidden):
    total = 0
    for layer in range(num_layers):
        n_in = 1 if layer == 0 else hidden
        total += 4 * hidden * (n_in + hidden) + 4 * hidden + 2 * hidden
    return total + hidden + 1


def load_flat(model, flat):
    """Inverse of flatten_weights, for the parity test (bias goes to bias_ih, bias_hh is zero)."""
    flat = np.asarray(flat, dtype=np.float32)
    expect = weight_count(model.num_layers, model.hidden_size)
    if flat.size != expect:
        raise ValueError(f"an LSTM of this shape needs {expect} weights, the file has {flat.size}")
    h, pos = model.hidden_size, 0

    def take(n):
        nonlocal pos
        out = flat[pos:pos + n]
        pos += n
        return torch.from_numpy(out.copy())

    with torch.no_grad():
        for layer in range(model.num_layers):
            n_in = 1 if layer == 0 else h
            w = take(4 * h * (n_in + h)).reshape(4 * h, n_in + h)
            getattr(model.lstm, f"weight_ih_l{layer}").copy_(w[:, :n_in])
            getattr(model.lstm, f"weight_hh_l{layer}").copy_(w[:, n_in:])
            getattr(model.lstm, f"bias_ih_l{layer}").copy_(take(4 * h))
            getattr(model.lstm, f"bias_hh_l{layer}").zero_()
            take(2 * h)  # the initial h and c: zero in our files, the prewarm replaces them
        model.head.weight.copy_(take(h).reshape(1, h))
        model.head.bias.copy_(take(1))
    return model
