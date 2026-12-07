"""Regenerates the spectrum points of the master profiles (ADR-0356 decision 8).

Slope. Each profile has a target slope re pink noise in dB per octave,
defined the way the generator measures it: a least-squares regression over
log-spaced (1/6-octave) points from 100 Hz to 10 kHz. The values come from
brain/research/modern-master-spectral-targets.md section 6 (a 102-track
Creative-Commons corpus measured in the Finisher band grid, moved toward the
corpus at -9 LUFS and shrunk toward the old value). They replace Pestana's
Table 2 numbers, which were fitted on linear FFT bins and then read as a
log-spaced slope: about 0.5 dB/oct darker than the same spectrum measured
the generator's way (P. D. Pestana, Z. Ma, J. D. Reiss, A. Barbosa,
D. A. A. Black, "Spectral characteristics of popular commercial recordings
1950-2010", AES 135th Convention, 2013, paper 8960, Table 2).

Shape. The contour is shallower than its regression line below 4 kHz and
steeper above, the paper's conclusion ("around 5 dB per octave between 100
and 4000 Hz, becoming gradually steeper with higher frequencies, and a
severe low-cut around 60 Hz"). The 8-16 kHz part is not re-fitted: the
corpus is MP3 and says nothing above its encoder's low-pass.

Ours (not from any corpus): the low-end points under 100 Hz, the Side-over-
Mid targets and the compressor's law, kept per profile in OURS below and
justified in ADR-0356 section 7 by the measured pairwise distances.

Run: python3 gen_master_profiles.py ../data/profiles_master.json
It reads the file for ids, names, band limits and the keys it does not own,
and writes it back; running it twice gives the same bytes.
"""
import json, math, sys

PINK = 10 * math.log10(2)      # 3.0103 dB/oct, magnitude spectrum of pink noise
OCT = 20 * math.log10(2)       # a log-log slope of -1 is -6.0206 dB/oct

# profile id -> (target slope re pink dB/oct on 1/6-octave points, confidence, corpus used)
SLOPE = {
    "balanced":   (-2.00, "medium", "pop and loud half of the corpus"),
    "warm":       (-3.20, "low", "soul/jazz/blues, std 3.4 dB/oct: too wide to move"),
    "bright":     (-1.30, "medium", "hip-hop"),
    "acoustic":   (-3.90, "low", "folk, 6 LU quieter than the rest"),
    "electronic": (-1.60, "low", "corpus 2.4-2.8 darker but mostly ambient; kept near the old value"),
    "rock":       (-2.40, "medium", "rock"),
}
# profile id -> what is ours: low-end points re 100 Hz, band limits. (Side and
# compressor entries are added with the profile differentiation, below.)
OURS = {
    "balanced":   {"low": [(40, -14), (60, -5), (80, -1)], "band": [40, 16000]},
    "warm":       {"low": [(40, -12), (60, -4), (80, -1)], "band": [40, 16000]},
    "bright":     {"low": [(40, -14), (60, -5), (80, -1)], "band": [40, 16000]},
    "acoustic":   {"low": [(50, -12), (60, -7), (80, -2)], "band": [50, 16000]},
    "electronic": {"low": [(30, -6), (40, -2), (60, 0.5)], "band": [30, 16000]},
    "rock":       {"low": [(40, -14), (60, -5), (80, -1)], "band": [40, 16000]},
}
# The contour is shallower than its regression line below 4 kHz and steeper
# above (the paper's conclusion). These two offsets make the 100 Hz - 10 kHz
# regression of the points equal the target slope (checked below).
BELOW, ABOVE = 0.26, -2.54


def regression(points, lo=100.0, hi=10000.0):
    xs, ys = [], []
    f = lo
    while f <= hi * 1.0001:
        xs.append(math.log2(f)); ys.append(curve(points, f)); f *= 2 ** (1 / 6)
    n = len(xs); mx = sum(xs) / n; my = sum(ys) / n
    return sum((x - mx) * (y - my) for x, y in zip(xs, ys)) / sum((x - mx) ** 2 for x in xs)


def curve(points, f):
    hz = [p[0] for p in points]; db = [p[1] for p in points]
    if f <= hz[0]: return db[0]
    if f >= hz[-1]: return db[-1]
    i = 1
    while hz[i] < f: i += 1
    t = math.log(f / hz[i - 1]) / math.log(hz[i] / hz[i - 1])
    return db[i - 1] + t * (db[i] - db[i - 1])


def points_for(s, low):
    a, b = s + BELOW, s + ABOVE
    pts = list(low) + [(100, 0.0)]
    for f in (250, 1000, 2000, 4000):
        pts.append((f, a * math.log2(f / 100)))
    top = a * math.log2(40)
    for f in (8000, 16000):
        pts.append((f, top + b * math.log2(f / 4000)))
    return [(f, round(d, 1)) for f, d in pts], s


path = sys.argv[1]
doc = json.load(open(path, encoding="utf-8"))
for p in doc["profiles"]:
    slope, confidence, evidence = SLOPE[p["id"]]
    ours = OURS[p["id"]]
    pts, s = points_for(slope, ours["low"])
    got = regression(pts)
    assert abs(got - s) < 0.2, (p["id"], got, s)
    p["spectrum"] = {"hz": [f for f, _ in pts], "db": [d for _, d in pts]}
    p["band_hz"] = ours["band"]
    for key in ("side", "dynamics"):
        if key in ours:
            p[key] = ours[key]
    p["source"] = ("Slope %.2f dB/oct re pink (100 Hz-10 kHz, 1/6-octave regression), confidence %s: modern-corpus "
                   "target (%s), brain/research/modern-master-spectral-targets.md section 6, ADR-0356 decision 8; "
                   "contour split at 4 kHz after Pestana et al., AES 135 (2013) paper 8960; 8-16 kHz contour not "
                   "re-fitted (MP3 corpus); low end, side and compressor: ours" % (s, confidence, evidence))
    print(p["id"], "target %.2f dB/oct re pink, points regress to %.2f" % (s, got), pts)

# One profile per line group, keys in the reader's order.
def dump(p):
    keys = ["id", "name", "source", "spectrum", "side", "band_hz", "tonal", "air_max_db", "dynamics"]
    return "    {\n" + ",\n".join('      "%s": %s' % (k, json.dumps(p[k], ensure_ascii=False)) for k in keys) + "\n    }"

out = '{\n  "schema": 1,\n  "scope": "%s",\n  "profiles": [\n' % doc["scope"]
out += ",\n".join(dump(p) for p in doc["profiles"]) + "\n  ]\n}\n"
open(path, "w", encoding="utf-8").write(out)
