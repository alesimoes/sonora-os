# SPDX-License-Identifier: GPL-3.0-or-later
"""The engine and analyzer side of tools/rack-finish-solve: reads and writes the
Finisher inserts, renders and compares. Same safety rules as rack-role-levels
(committed single-purpose jobs, Main bypass restored, a restore that never
raises). Every function takes the `agent` (MCP client), so tests use fakes."""
import json
import os
import subprocess

import rack_finish_model as m
import rack_levels_engine as eng

OK_EXIT = (0, 3)  # sonora-analyze: 3 = a tolerance missed, the report is still printed


class FinishError(Exception):
    pass


def analyze_compare(analyze, a_path, b_path):
    """`sonora-analyze compare A B` as a dict; B is the rack file."""
    p = subprocess.run([analyze, "compare", a_path, b_path], capture_output=True)
    if p.returncode not in OK_EXIT:
        raise FinishError("sonora-analyze compare failed (%d): %s" % (p.returncode, p.stderr.decode(errors="replace")[:300]))
    try:
        return json.loads(p.stdout.decode())
    except ValueError as e:
        raise FinishError("sonora-analyze compare printed no JSON: %s" % e)


def read_params(agent, insert, specs):
    """insert.get lists overrides only: an absent param is its descriptor default."""
    got = eng.reading(agent, lambda: eng.data_of(agent.call("insert.get", {"insert": insert})))
    out = {k: sp.default for k, sp in specs.items()}
    for p in got.get("params", []):
        key = p.get("key", p.get("id"))
        if key in out:
            out[key] = float(p.get("value", out[key]))
    return out


def write_params(agent, insert, params, why):
    """One insert.set_params batch, committed (a render plays the live document)."""
    def go():
        agent.call("insert.set_params", {"insert": insert, "reason": why,
                                         "params": [{"id": k, "value": round(float(v), 3)} for k, v in sorted(params.items())]})
    eng.step(agent, why, go)


class EngineEnv:
    """What rack_finish_solve.solve needs from the outside."""

    def __init__(self, agent, ls, listing, groups, refs, analyze, folder, window, sleep, marker):
        self.agent, self.ls, self.listing, self.groups, self.refs = agent, ls, listing, groups, refs
        self.analyze, self.folder, self.window, self.sleep, self.marker = analyze, folder, window, sleep, marker
        self.n, self.ref_cache, self.main_ids = 0, {}, [i["id"] for i in listing.main_inserts]
        self.bypassed = False

    def roles(self):
        return sorted(r for r in self.groups if any(f["strip"] in self.groups[r] for f in self.listing.finishers))

    def has_reference(self, scope):
        return scope in self.refs

    def inserts(self, scope):
        if scope == "master":
            return list(self.main_ids)
        return [f["id"] for f in self.listing.finishers if f["strip"] in self.groups.get(scope, [])]

    def params(self, insert, kind):
        return read_params(self.agent, insert, m.MASTER_SPECS if kind == "master" else m.TRACK_SPECS)

    def write(self, insert, params, why):
        write_params(self.agent, insert, params, why)

    def set_main_bypass(self, on, why):
        eng.set_bypass(self.agent, self.main_ids, {i: on for i in self.main_ids}, why)
        self.bypassed = on

    def render_scope(self, scope):
        self.n += 1
        if scope == "mix":
            return self.ls.bounce_to(self.agent, self.folder, "%s-%02d" % (self.marker, self.n))
        strips = list(self.groups[scope])
        self.set_main_bypass(True, "rack-finish-solve: Main bypass")
        try:
            return eng.render(self.agent, self.folder, strips, self.window[0], self.window[1],
                              self.ls.wav_complete, self.ls.bounce_candidates, self.sleep)
        finally:
            self.set_main_bypass(False, "rack-finish-solve: Main back")

    def compare(self, scope):
        ref = self.refs.get(scope)
        if ref is None:
            raise FinishError("no reference file for '%s' (--reference / --role-ref)" % scope)
        path = self.render_scope(scope)
        cmp = analyze_compare(self.analyze, ref, path)
        if scope not in self.ref_cache:  # the reference's own stereo: compare with the files swapped
            self.ref_cache[scope] = analyze_compare(self.analyze, path, ref).get("stereo", {})
        return cmp

    def reference_stereo(self, scope):
        return self.ref_cache[scope]

    def restore(self, originals):
        """Back to the recorded values and an un-bypassed Main; never raises;
        returns the inserts still wrong and why."""
        bad, why = [], ""
        try:
            if self.agent.job_open:
                self.agent.rollback()
        except Exception as e:
            return sorted(originals), "rollback: %s" % e
        if self.bypassed:
            try:
                self.set_main_bypass(False, "rack-finish-solve: restore Main")
            except Exception as e:
                bad, why = ["Main bypass"], str(e)
        for ins in sorted(originals):
            try:
                write_params(self.agent, ins, originals[ins], "rack-finish-solve: restore")
            except Exception as e:
                bad.append(ins)
                why = why or str(e)
        return bad, why


def marker_of(out_path):
    return "rack-" + os.path.splitext(os.path.basename(out_path))[0]
