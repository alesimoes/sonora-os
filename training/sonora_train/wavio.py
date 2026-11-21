# SPDX-License-Identifier: GPL-3.0-or-later
"""Mono 32-bit float WAV, the files neural-render writes and reads.

Written by hand so the trainer needs nothing beyond numpy, and so a file
that is not the one expected (stereo, 16-bit) is refused with a sentence.
"""
import struct

import numpy as np


def read_wav(path):
    """Returns (samples float32 [n], rate). Mono IEEE float only."""
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError(f"{path}: not a RIFF/WAVE file")
    pos, fmt, payload = 12, None, None
    while pos + 8 <= len(data):
        tag = data[pos:pos + 4]
        size = struct.unpack("<I", data[pos + 4:pos + 8])[0]
        body = data[pos + 8:pos + 8 + size]
        if tag == b"fmt ":
            fmt = struct.unpack("<HHIIHH", body[:16])
        elif tag == b"data":
            payload = body
        pos += 8 + size + (size & 1)
    if fmt is None or payload is None:
        raise ValueError(f"{path}: no fmt or data chunk")
    tag, channels, rate, _, _, bits = fmt
    if tag != 3 or bits != 32 or channels != 1:
        raise ValueError(f"{path}: expected mono 32-bit float, got format {tag}, {channels} ch, {bits} bit")
    return np.frombuffer(payload, dtype="<f4").astype(np.float32), rate


def write_wav(path, samples, rate):
    x = np.ascontiguousarray(samples, dtype="<f4")
    payload = x.tobytes()
    header = (b"RIFF" + struct.pack("<I", 36 + len(payload)) + b"WAVEfmt " +
              struct.pack("<IHHIIHH", 16, 3, 1, int(rate), int(rate) * 4, 4, 32) +
              b"data" + struct.pack("<I", len(payload)))
    with open(path, "wb") as f:
        f.write(header + payload)
