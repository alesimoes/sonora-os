"""Regenerates the spectrum points of the master profiles from published slopes.

Source: P. D. Pestana, Z. Ma, J. D. Reiss, A. Barbosa, D. A. A. Black,
"Spectral characteristics of popular commercial recordings 1950-2010",
AES 135th Convention, 2013, paper 8960: Table 2 (spectral slope per genre:
the log-log regression of the average magnitude spectrum, 100 Hz - 10 kHz)
and the conclusion ("around 5 dB per octave between 100 and 4000 Hz,
becoming gradually steeper with higher frequencies, and a severe low-cut
around 60 Hz"). Only those published numbers are used.
"""
import json, math, sys

PINK = 10 * math.log10(2)      # 3.0103 dB/oct, magnitude spectrum of pink noise
OCT = 20 * math.log10(2)       # a log-log slope of -1 is -6.0206 dB/oct

# profile id -> (genre in Table 2, its spectral slope, low-end points re 100 Hz, band limits)
MASTER = {
    "balanced":   ("Pop",   -0.9433, [(40, -14), (60, -5), (80, -1)], [40, 16000]),
    "warm":       ("Soul",  -1.0303, [(40, -12), (60, -4), (80, -1)], [40, 16000]),
    "bright":     ("Disco", -0.8042, [(40, -14), (60, -5), (80, -1)], [40, 16000]),
    "acoustic":   ("Folk",  -1.1824, [(50, -12), (60, -7), (80, -2)], [50, 16000]),
    "electronic": ("Elect.", -0.7461, [(30, -6), (40, -2), (60, 0.5)], [30, 16000]),
    "rock":       ("Rock",  -0.9793, [(40, -14), (60, -5), (80, -1)], [40, 16000]),
}
# The contour is shallower than its regression line below 4 kHz and steeper
# above (the paper's conclusion). These two offsets make the 100 Hz - 10 kHz
# regression of the points equal the published slope (checked below).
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


def points_for(slope, low):
    s = OCT * slope + PINK          # dB/oct re pink over 100 Hz - 10 kHz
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
    genre, slope, low, band = MASTER[p["id"]]
    pts, s = points_for(slope, low)
    got = regression(pts)
    assert abs(got - s) < 0.2, (p["id"], got, s)
    p["spectrum"] = {"hz": [f for f, _ in pts], "db": [d for _, d in pts]}
    p["band_hz"] = band
    p["source"] = ("Pestana et al., AES 135 (2013) paper 8960, Table 2: %s, spectral slope %.4f "
                   "(%.2f dB/oct re pink, 100 Hz-10 kHz); low end and side: ours" % (genre, slope, s))
    print(p["id"], "published %.2f dB/oct re pink, points regress to %.2f" % (s, got), pts)

# One profile per line group, keys in the reader's order.
def dump(p):
    keys = ["id", "name", "source", "spectrum", "side", "band_hz", "tonal", "air_max_db", "dynamics"]
    return "    {\n" + ",\n".join('      "%s": %s' % (k, json.dumps(p[k], ensure_ascii=False)) for k in keys) + "\n    }"

out = '{\n  "schema": 1,\n  "scope": "%s",\n  "profiles": [\n' % doc["scope"]
out += ",\n".join(dump(p) for p in doc["profiles"]) + "\n  ]\n}\n"
open(path, "w", encoding="utf-8").write(out)
