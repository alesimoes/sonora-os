# SPDX-License-Identifier: GPL-3.0-or-later
"""The ADR-0309/0311 CMA-ES proposal as Shape's warm start.

`--baseline FILE` is a chain proposal (chain_proposal.h, schema 1): steps of
{plugin_id, params: [{id, value}]}. Only the five Shape natives and the
parameters Shape fits are read; anything else in the file is ignored, never an
error (the proposal may also carry a trim EQ or a mode switch). The plugin id may
carry the `org.sonora.` prefix. The result is a {key: native value} dict for
ShapeTwin.set_native, plus the key set so the fit knows what the baseline decided.
"""
import json

from .shape import KEYS

PREFIX = "org.sonora."


class BaselineError(ValueError):
    pass


def parse_baseline(text):
    try:
        doc = json.loads(text)
    except json.JSONDecodeError as e:
        raise BaselineError(f"baseline is not JSON: {e}") from e
    if not isinstance(doc, dict) or doc.get("schema") != 1 or not isinstance(doc.get("steps"), list):
        raise BaselineError("baseline is not a chain proposal (schema 1 with steps)")
    values, bells_seen = {}, 0
    for step in doc["steps"]:
        plugin = str(step.get("plugin_id", ""))
        plugin = plugin[len(PREFIX):] if plugin.startswith(PREFIX) else plugin
        if plugin == "eq":
            bells_seen += 1
            if bells_seen > 1:       # the template's post-EQ is the plugin's trim, not Shape
                continue
        for p in step.get("params", []):
            key = f"{plugin}.{p.get('id')}"
            if key in KEYS or key == "gate.threshold":
                values[key] = float(p["value"])
    return values


def read_baseline(path):
    with open(path, encoding="utf-8") as f:
        return parse_baseline(f.read())
