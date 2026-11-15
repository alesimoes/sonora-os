#!/usr/bin/env python3
"""The harness feedback loop's command line (skill `retro`).

  retro.py report  [--days 7] [--top 10] [--out FILE]
  retro.py accept  ID --note "PR #812: pre-pr checks ADR numbers"
  retro.py reject  ID --why "the failure is the daemon's, not a rule's"
  retro.py verdict

--events DIR is the daemon checkout's planning/orchestrator (default: this
checkout's). The ledger lives in .harness/retro/ledger.json (ignored by git)
unless --ledger says otherwise. Reading the log never changes it.
"""
import argparse
import os
import sys

TOOLS = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, TOOLS)
from harness import retro_ledger, retro_report  # noqa: E402

ROOT = os.path.dirname(TOOLS)


def _parser():
    ap = argparse.ArgumentParser(prog="retro.py")
    ap.add_argument("--events", default=os.path.join(
        ROOT, "planning", "orchestrator"))
    ap.add_argument("--ledger", default=os.path.join(
        ROOT, ".harness", "retro", "ledger.json"))
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("report")
    r.add_argument("--days", type=float, default=7)
    r.add_argument("--top", type=int, default=10)
    r.add_argument("--out")
    a = sub.add_parser("accept")
    a.add_argument("id")
    a.add_argument("--note", required=True)
    j = sub.add_parser("reject")
    j.add_argument("id")
    j.add_argument("--why", required=True)
    sub.add_parser("verdict")
    return ap


def main(argv):
    a = _parser().parse_args(argv)
    ledger = retro_ledger.load(a.ledger)
    if a.cmd == "report":
        text = retro_report.render(a.events, ledger, a.days, a.top)
        if a.out:
            with open(a.out, "w", encoding="utf-8") as f:
                f.write(text)
            print(a.out)
        else:
            print(text)
        return 0
    if a.cmd == "verdict":
        for sid, e in sorted(ledger.items()):
            if e.get("status") == "accepted":
                word, line = retro_ledger.verdict(e, a.events)
                print(f"{word:9} {sid} {e['signature']}: {line}")
        return 0
    try:
        if a.cmd == "accept":
            e = retro_ledger.accept(ledger, a.events, a.id, a.note)
        else:
            e = retro_ledger.reject(ledger, a.events, a.id, a.why)
    except KeyError as err:
        print(f"retro: {err.args[0]}", file=sys.stderr)
        return 1
    retro_ledger.save(a.ledger, ledger)
    print(f"{e['status']} {a.id} {e.get('signature')}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
