# SPDX-License-Identifier: GPL-3.0-or-later
"""tools/train.sh drumtone: the Tone Match Drum trainer's command line (ADR-0325 §5, drum_trainer_args()).

    tools/train.sh drumtone --class kick|snare --mode capture|isolated|mix
        --owner-hits MAP.json --reference-hits MAP.json --owner-audio A.wav --reference-audio R.wav
        [--print-audio P.wav] --baseline PROPOSAL.json --voice on|off --budget fast|best
        --good-enough on|off --out DIR

The arguments of that vector come first; the rest are extras the analyze pass may add:
the region offsets of the audio files (the hit maps carry file time, the audio is the region),
`--separator ID=LICENCE` (repeatable, for the card), `--owner-take-id`, and the test and
bench switches (`--quick`, `--arch nano`, `--base`, `--threads`, `--seed`, `--max-seconds`).

stdout: one progress JSON line at a time (progress.py). stderr: messages. Exit 0 done, 1 failed
(too few clean hits suggests another region), 2 usage, 130 cancelled by SIGTERM (the best so far is kept
only when it beats the baseline).
"""
import argparse
import sys

import torch

from . import hits as hits_mod
from .baseline import BaselineError
from .common import Cancel
from .pipeline import Options, Refused, run
from .progress import Progress


def _on_off(text):
    if text not in ("on", "off"):
        raise argparse.ArgumentTypeError("expected on or off")
    return text == "on"


def parse(argv):
    ap = argparse.ArgumentParser(prog="drumtone", description=__doc__.split("\n")[0])
    ap.add_argument("--class", dest="cls", required=True, choices=("kick", "snare"))
    ap.add_argument("--mode", required=True, choices=("capture", "isolated", "mix"))
    ap.add_argument("--owner-hits", required=True)
    ap.add_argument("--reference-hits", default="")
    ap.add_argument("--owner-audio", required=True)
    ap.add_argument("--reference-audio", default="")
    ap.add_argument("--print-audio", default="")
    ap.add_argument("--baseline", default="")
    ap.add_argument("--voice", type=_on_off, default=False)
    ap.add_argument("--budget", default="fast", choices=("fast", "best"))
    ap.add_argument("--good-enough", type=_on_off, default=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--owner-offset-s", type=float, default=0.0)
    ap.add_argument("--reference-offset-s", type=float, default=0.0)
    ap.add_argument("--owner-take-id", default="")
    ap.add_argument("--separator", action="append", default=[], metavar="ID=LICENCE")
    ap.add_argument("--nam-version", default="0.5.4", choices=("0.5.4", "0.6.0"))
    ap.add_argument("--device", default="auto", choices=("auto", "cpu", "cuda"))
    ap.add_argument("--threads", type=int, default=8)
    ap.add_argument("--seed", type=int, default=20261121)
    ap.add_argument("--max-seconds", type=float, default=0.0)
    ap.add_argument("--quick", action="store_true", help="a few iterations and the small net (tests)")
    ap.add_argument("--arch", default="feather", choices=("feather", "nano"))
    ap.add_argument("--base", default="", help="an identity-distilled base .nam to start Timbre from")
    a = ap.parse_args(argv)
    if a.mode != "capture" and not (a.reference_hits and a.reference_audio):
        ap.error("modes isolated and mix need --reference-hits and --reference-audio")
    return a


def options_from(a):
    return Options(cls=a.cls, mode=a.mode, owner_hits=a.owner_hits, reference_hits=a.reference_hits,
                   owner_audio=a.owner_audio, reference_audio=a.reference_audio, print_audio=a.print_audio,
                   baseline=a.baseline, voice=a.voice, budget="quick" if a.quick else a.budget,
                   good_enough=a.good_enough, out=a.out, owner_offset_s=a.owner_offset_s,
                   reference_offset_s=a.reference_offset_s, owner_take_id=a.owner_take_id, separators=a.separator,
                   seed=a.seed, nam_version=a.nam_version, base=a.base, arch=a.arch, max_seconds=a.max_seconds)


def main(argv=None):
    a = parse(sys.argv[1:] if argv is None else argv)
    torch.set_num_threads(a.threads)
    if a.device == "cuda" and not torch.cuda.is_available():
        print("drumtone: --device cuda asked for, but torch.cuda.is_available() is False; training on the CPU",
              file=sys.stderr)
    if a.voice:
        print("drumtone: Voice is not part of this trainer yet (slice D4); fitting Shape and Timbre only",
              file=sys.stderr)
    cancel = Cancel().install()
    try:
        code, result = run(options_from(a), Progress(), cancel)
    except (Refused, hits_mod.HitMapError, BaselineError) as e:
        print(f"drumtone: {e}", file=sys.stderr)
        return 1
    print(f"drumtone: {result['kept']} kept, tier {result['tier']}, stop {result['stop']}; "
          f"files in {a.out}", file=sys.stderr)
    return code


if __name__ == "__main__":
    sys.exit(main())
