"""How full a running agent's context is, measured, and the one nudge per band.

The rule "near 150k write the handoff" (CLAUDE.md, OPERATIONS.md "Spending
context") was left to each agent's own guess, and a model does not know how
much context it has used. The transcript does: every assistant entry carries
the API `usage`, and input + cache read + cache creation + output is the size
of the context at that turn. The inbox hook (harness.py) reads it after each
tool call and, when the run crosses a band, adds one line to the agent's
context with the action that band asks for. Each band speaks once per run.

Flat imports only: harness.py loads this file with tools/harness on sys.path.
It must stay cheap (the tail of the transcript, never the whole file) and
never raise into the hook.
"""
import json
import os
import time

DEFAULT_WINDOW = 200_000
TAIL_BYTES = 256 * 1024
# (lowest percent, band, what the agent does at it). Highest band first.
BANDS = (
    (80, "critical",
     "Write the handoff now (handoff skill), commit to the branch and "
     "report; a fresh agent continues from the handoff."),
    (60, "high",
     "Close the current stage: commit to the branch and update the "
     "handoff (planning/handoffs/<branch>.md) before going on."),
)
STATE_NAME = "context.json"


def window():
    """The context window the runs use. SONORA_CONTEXT_WINDOW overrides it;
    a 1M run sets it to 1000000."""
    try:
        w = int(os.environ.get("SONORA_CONTEXT_WINDOW", ""))
    except ValueError:
        w = 0
    return w if w > 0 else DEFAULT_WINDOW


def _tail_lines(path, limit=TAIL_BYTES):
    with open(path, "rb") as f:
        f.seek(0, os.SEEK_END)
        size = f.tell()
        f.seek(max(0, size - limit))
        data = f.read()
    lines = data.decode("utf-8", "replace").splitlines()
    return lines[1:] if size > limit else lines  # the first may be cut


def usage_tokens(usage):
    if not isinstance(usage, dict):
        return 0
    total = 0
    for key in ("input_tokens", "cache_read_input_tokens",
                "cache_creation_input_tokens", "output_tokens"):
        v = usage.get(key)
        if isinstance(v, int) and v > 0:
            total += v
    return total


def measure(transcript_path):
    """(tokens, model) of the newest assistant turn with usage, or None."""
    try:
        lines = _tail_lines(transcript_path)
    except (OSError, TypeError, ValueError):
        return None
    for ln in reversed(lines):
        try:
            e = json.loads(ln)
        except ValueError:
            continue
        if not isinstance(e, dict) or e.get("type") != "assistant":
            continue
        msg = e.get("message") or {}
        tokens = usage_tokens(msg.get("usage"))
        if tokens:
            return tokens, msg.get("model") or ""
    return None


def band_for(pct):
    for low, name, action in BANDS:
        if pct >= low:
            return low, name, action
    return None


def state_path():
    """Beside the run's result.json: one file per run, read by the
    dashboard. None outside a harness run."""
    res = os.environ.get("SONORA_RESULT_PATH")
    return os.path.join(os.path.dirname(res), STATE_NAME) if res else None


def _load(path):
    try:
        with open(path, encoding="utf-8") as f:
            doc = json.load(f)
        return doc if isinstance(doc, dict) else {}
    except (OSError, ValueError):
        return {}


def _save(path, doc):
    tmp = path + ".tmp"
    try:
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(doc, f)
        os.replace(tmp, path)
    except OSError:
        pass


def notice(transcript_path, path=None, now=None):
    """The line to add to the agent's context, or "" (nothing new to say).

    Records the latest measurement for the dashboard either way. A band
    speaks once: the state remembers the highest band already announced, so
    a run that stays at 70% hears it once, and one that compacts back below
    60% and climbs again is not told twice."""
    m = measure(transcript_path)
    if not m:
        return ""
    tokens, model = m
    win = window()
    pct = min(100, tokens * 100 // win)
    path = path or state_path()
    doc = _load(path) if path else {}
    said = doc.get("announced", 0)
    band = band_for(pct)
    text = ""
    if band and band[0] > said:
        low, name, action = band
        text = (f"[context: ~{pct}% full, {tokens:,} of {win:,} tokens "
                f"(measured), {name}] {action}")
        said = low
    if path:
        _save(path, {"tokens": tokens, "window": win, "pct": pct,
                     "model": model, "announced": said,
                     "at": now if now is not None else time.time()})
    return text
