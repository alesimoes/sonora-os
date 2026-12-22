# SPDX-License-Identifier: GPL-3.0-or-later
"""Finding a finished bounce file in a session folder (split out of
tools/rack-loud-solve.py to keep that file small; no engine here)."""
import os
import re
import time


class RackError(Exception):
    pass


def wav_complete(path):
    """RIFF size and the data chunk both agree with the file size (the sink
    renders to a .render file and a 0-byte placeholder sits at the final name
    until it is done; a half-written WAV has a short data chunk)."""
    with open(path, "rb") as f:
        raw = f.read(12)
        if len(raw) < 12 or raw[:4] != b"RIFF" or raw[8:12] != b"WAVE":
            return False
        total = os.path.getsize(path)
        if int.from_bytes(raw[4:8], "little") + 8 != total:
            return False
        pos = 12
        while pos + 8 <= total:
            f.seek(pos)
            hdr = f.read(8)
            size = int.from_bytes(hdr[4:8], "little")
            if hdr[:4] == b"data":
                return pos + 8 + size <= total
            pos += 8 + size + (size & 1)
    return False


def bounce_candidates(folder, name):
    """The engine names the file <name>_NN.wav (bounce_sink.cpp: NN is the
    first free number, so _02 when _01 exists)."""
    d = os.path.join(folder, "Bounced Files")
    if not os.path.isdir(d):
        return []
    pat = re.compile(r"^%s_(\d{2,})\.wav$" % re.escape(name))
    return sorted(os.path.join(d, f) for f in os.listdir(d) if pat.match(f))


def wait_for_bounce(folder, name, before=(), polls=600, pause=0.5, sleep=time.sleep):
    """Lowest new <name>_NN.wav, once its size is > 44 and equal over two polls
    and its WAV header is consistent. Bounded by polls, not by the clock."""
    last = {}
    for _ in range(polls):
        for path in bounce_candidates(folder, name):
            if path in before:
                continue
            size = os.path.getsize(path)
            if size > 44 and last.get(path) == size and wav_complete(path):
                return path
            last[path] = size
            break  # the lowest new match is the one that counts
        sleep(pause)
    raise RackError("the bounce %s_NN.wav in %s/Bounced Files did not appear or finish" % (name, folder))
