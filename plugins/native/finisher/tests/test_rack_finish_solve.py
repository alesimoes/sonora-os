# SPDX-License-Identifier: GPL-3.0-or-later
"""tools/rack-finish-solve (plan finisher.role_rack 11h, section 5.6) against a
fake world made of the solver's own analog models: the reference is the rack with
known target parameters, `compare` reports target minus current (A - B, negative =
rack stronger). No engine, no analyzer, no network, no clock.
Usage: test_rack_finish_solve.py TOOLS_DIR
"""
import importlib.util
import os
import sys

tools = os.path.abspath(sys.argv[1])
sys.path.insert(0, tools)
import rack_finish_engine as fe  # noqa: E402
import rack_finish_model as m  # noqa: E402
import rack_finish_solve as fs  # noqa: E402
import rack_finish_stages as st  # noqa: E402


def check(cond, what):
    if not cond:
        print("FAIL: " + what)
        sys.exit(1)


FREQS = [31.5 * 2 ** (i / 6.0) for i in range(57)]
TARGET_MASTER = {"air": -11.0, "air_hz": 14000.0, "hicut_hz": 22000.0, "hicut_slope": 1.0,
                 "note1_hz": 127.0, "note1_db": -3.0, "note1_q": 4.0,
                 "note2_hz": 508.0, "note2_db": 2.5, "note2_q": 3.0,
                 "note3_hz": 1000.0, "note3_db": 0.0, "note3_q": 2.0,
                 "note4_hz": 9900.0, "note4_db": 6.0, "note4_q": 2.5}
TARGET_TRACK = {"hicut_hz": 9000.0, "hicut_slope": 2.0, "mono_hz": 150.0, "width_hz": 400.0,
                "width_low": 200.0, "width_high": 90.0}
STEREO = (("<150", 80.0), ("150-400", 245.0), ("0.4-2k", 900.0))
BASE_SM = -8.0


def defaults(specs):
    return {k: s.default for k, s in specs.items()}


class FakeEnv:
    """The reference = the target parameters; the rack = whatever was written."""

    def __init__(self, fail_on_write=None, cut_here=False, offset_db=0.0):
        self.params_of = {"ins:main": defaults(m.MASTER_SPECS), "ins:gb": defaults(m.TRACK_SPECS)}
        self.write_log, self.compares, self.fail_on_write = [], 0, fail_on_write
        self.cut_here, self.offset_db = cut_here, offset_db
        self.refs = {"mix", "guitar_bus"}
        self.restored = None

    def roles(self):
        return ["guitar_bus"]

    def has_reference(self, scope):
        return scope in self.refs

    def inserts(self, scope):
        return ["ins:main"] if scope == "master" else ["ins:gb"]

    def params(self, insert, kind):
        return dict(self.params_of[insert])

    def write(self, insert, params, why):
        if self.fail_on_write is not None and len(self.write_log) >= self.fail_on_write:
            raise fe.FinishError("write refused")
        self.write_log.append((insert, dict(params)))
        self.params_of[insert].update(params)

    def restore(self, originals):
        self.restored = originals
        for ins, vals in originals.items():
            self.params_of[ins].update(vals)
        return [], ""

    def _bands(self, fn):
        return [{"center_hz": f, "gain_db": fn(f) + self.offset_db, "cut_here": self.cut_here and f > 19000.0,
                 "level_db": -30.0, "target_db": -30.0} for f in FREQS]

    def stereo(self, p):
        bands = []
        for n, f in STEREO:
            sm = BASE_SM + m.side_gain_db(f, p)
            bands.append({"name": n, "correlation": m.corr_of(sm), "side_mid_db": sm})
        return {"bands": bands}

    def compare(self, scope):
        self.compares += 1
        if scope == "mix":
            cur = self.params_of["ins:main"]
            fn = lambda f: m.master_db(f, TARGET_MASTER) - m.master_db(f, cur)
            return {"bands": self._bands(fn), "loudness": {"integrated_lufs": -18.0}, "stereo": {}}
        cur = self.params_of["ins:gb"]
        fn = lambda f: (m.hicut_db(f, TARGET_TRACK["hicut_hz"], 2) - m.hicut_db(f, cur["hicut_hz"], cur["hicut_slope"]))
        return {"bands": self._bands(fn), "loudness": {"integrated_lufs": -18.0}, "stereo": self.stereo(cur)}

    def reference_stereo(self, scope):
        return self.stereo(TARGET_TRACK)


def band_err(env, lo, hi):
    cmp = env.compare("mix")
    return max(abs(b["gain_db"]) for b in cmp["bands"] if lo <= b["center_hz"] <= hi)


# Models: -3 dB at the cut, shelf asymptote, bell peak.
check(abs(m.hicut_db(9000.0, 9000.0, 2) + 3.01) < 0.02, "hicut -3 dB at its corner")
check(abs(m.high_shelf_db(20000.0, -10.0, 4000.0) + 10.0) < 0.3, "shelf reaches its gain")
check(abs(m.bell_db(1000.0, 6.0, 1000.0, 2.0) - 6.0) < 0.01, "bell peak is its gain")
check(abs(m.side_gain_db(1000.0, dict(TARGET_TRACK, mono_hz=20.0, width_low=100, width_high=100))) < 0.01,
      "width 100/100 is neutral")

# Full run: air, high cut, width, notes.
env = FakeEnv()
rep = fs.solve(env)
check(band_err(env, 8000.0, 18000.0) <= 0.5, "air: max error 8-18 kHz <= 0.5 dB, got %.2f" % band_err(env, 8000.0, 18000.0))
check(rep["out_of_tolerance"] == [], "gates met: %s" % rep["out_of_tolerance"])
gb = env.params_of["ins:gb"]
check(abs(gb["hicut_hz"] - 9000.0) < 400.0 and gb["hicut_slope"] == 2.0, "guitar high cut found: %s" % gb)
for n, f in STEREO:
    got = [b for b in env.stereo(gb)["bands"] if b["name"] == n][0]
    want = [b for b in env.stereo(TARGET_TRACK)["bands"] if b["name"] == n][0]
    check(abs(got["correlation"] - want["correlation"]) <= 0.05 and abs(got["side_mid_db"] - want["side_mid_db"]) <= 1.0,
          "width band %s: %s vs %s" % (n, got, want))
check(abs(env.params_of["ins:main"]["note1_db"]) > 0.5, "note 1 was written")
for ins, p in env.write_log:  # every value inside its descriptor range
    specs = m.MASTER_SPECS if ins == "ins:main" else m.TRACK_SPECS
    check(all(specs[k].lo - 1e-6 <= v <= specs[k].hi + 1e-6 for k, v in p.items()), "write in range: %s" % p)
check(all(k not in ("tilt", "loud", "trim") for _i, p in env.write_log for k in p), "only the 11h params are written")
check(all(k not in ("note4_hz", "note4_db", "note4_q") or i == "ins:main" for i, p in env.write_log for k in p),
      "note 4 stays the Air bell")

# Deterministic: the same world gives the same writes and report.
env2 = FakeEnv()
rep2 = fs.solve(env2)
check(env2.write_log == env.write_log and rep2 == rep, "two runs are identical")

# Dry run writes nothing and prints the plan.
env3 = FakeEnv()
rep3 = fs.solve(env3, dry_run=True)
check(env3.write_log == [] and rep3["writes"] and rep3["dry_run"], "dry run plans, writes nothing")
check("PLAN" in fs.text(rep3), "dry run text names the plan")
check(env3.compares <= 4, "dry run measures only the baselines (%d)" % env3.compares)

# Render budget guard.
env4 = FakeEnv()
rep4 = fs.solve(env4, max_renders=2)
check(env4.compares <= 2 and any("budget" in n for n in rep4["notices"]), "max-renders is a hard cap, with a notice")

# A baseline that cannot be this material is refused before any write.
env5 = FakeEnv(offset_db=30.0)
try:
    fs.solve(env5)
    check(False, "wrong baseline must be refused")
except fe.FinishError as e:
    check("nothing was written" in str(e) and env5.write_log == [], "baseline refused, nothing written")

# A failed write restores every value written before it.
env6 = FakeEnv(fail_on_write=2)
before = {k: dict(v) for k, v in env6.params_of.items()}
try:
    fs.solve(env6)
    check(False, "the failure must propagate")
except fe.FinishError:
    pass
check(env6.params_of == before and env6.restored, "failed run restored the baseline values")

# cut_here bands are never fitted (they may only be cut).
env7 = FakeEnv(cut_here=True)
fs.solve(env7)
check(all(not b.get("cut_here") for b in st.usable(env7.compare("mix")["bands"], 8000.0, 20000.0)), "cut_here bands skipped")

# No role reference: the guitar stages are skipped with a notice.
env8 = FakeEnv()
env8.refs = {"mix"}
rep8 = fs.solve(env8)
check(any("no reference" in n for n in rep8["notices"]) and "ins:gb" not in [i for i, _ in env8.write_log],
      "no reference, no guitar writes")

# Peak finder: Q from the half-gain width, sign kept (negative = rack stronger = cut).
pk = st.peaks([{"center_hz": f, "gain_db": -4.0 if abs(f - 127) < 8 else 0.0} for f in FREQS])
check(pk and abs(pk[0][0] - 127) < 20 and pk[0][1] < 0 and 0.5 <= pk[0][2] <= 12.0, "peak found with sign and Q: %s" % pk)

# CLI: spec file path and refusals before any engine call.
import importlib.machinery  # noqa: E402
loader = importlib.machinery.SourceFileLoader("rack_finish_solve_cli", os.path.join(tools, "rack-finish-solve"))
cli = importlib.util.module_from_spec(importlib.util.spec_from_loader("rack_finish_solve_cli", loader))
loader.exec_module(cli)
os.environ.pop("SONORA_AGENT_TOKEN", None)
base = ["/nonexistent-session", "--endpoint", "/nonexistent.sock", "--roles", "r.json", "--reference", "ref.wav"]
check(cli.main(base + ["--out", os.path.join(tools, "nonexistent-report.json")]) == 1, "no token: refused")
check(cli.main(base + ["--out", os.path.join(tools, "rack-finish-solve")]) == 2, "--out exists: refused")
try:
    cli.main(["/s", "--roles", "r.json", "--reference", "ref.wav", "--out", "o.json"])
    check(False, "--endpoint is required")
except SystemExit as e:
    check(e.code == 2, "--endpoint is required (usage exit 2)")
try:
    cli.main(base + ["--out", "o.json", "--token", "x"])
    check(False, "no token option")
except SystemExit as e:
    check(e.code == 2, "the token is only read from the environment")
check(fe.marker_of("/a/b/finish-1.json") == "rack-finish-1", "session marker is rack-<basename of --out>")
print("OK")
