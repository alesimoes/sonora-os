# SPDX-License-Identifier: GPL-3.0-or-later
"""tools/train.sh render CONFIG: render the dataset a config names and print its hashes."""
import json
import os
import sys

from .dataset import render_dataset


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if len(argv) != 1:
        print("usage: render CONFIG", file=sys.stderr)
        return 2
    config = os.path.abspath(argv[0])
    here = os.path.dirname(config)
    with open(config, encoding="utf-8") as f:
        cfg = json.load(f)
    job = os.path.normpath(os.path.join(here, cfg["job"]))
    out = os.path.normpath(os.path.join(here, "..", "out", cfg["name"], "data"))
    sets, rate = render_dataset(os.environ["NEURAL_RENDER"], job, out)
    for name, info in sets.items():
        print(f"{name}: {info['frames']} frames at {rate:.0f} Hz, sha256 {info['sha256']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
