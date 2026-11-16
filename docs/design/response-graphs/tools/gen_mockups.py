#!/usr/bin/env python3
"""Draws the response-graph mockups (SVG, then PNG with rsvg-convert).

Original artwork, written from scratch for this repo (no external assets).
Run from anywhere:  python3 -I gen_mockups.py   (writes next to ../)
Fonts: the SVGs name "DejaVu Sans" / sans-serif only; no font file is shipped.
"""
import math
import os
import random
import subprocess

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")

THEMES = {
    "dark": dict(
        window="#1a1d22", well="#0d0f12", gridMinor="#1c2026", gridMajor="#2a2f36",
        zeroLine="#5b636d", axisText="#a3abb5", text="#e8ebef", textDim="#7c8590",
        accent="#3fc1b0", caution="#e8b04b", alarm="#ff5a5f", bypass="#9d7cf0",
        level="#4cc38a", preFill="#a3abb5", postLine="#e8ebef", peak="#e8b04b",
        nodeFace="#1a1d22", border="#3a4048", callout="#f2c14e",
        bands=["#7ec8f2", "#4cc38a", "#b8dc64", "#e8b04b", "#f08a5d", "#ff7a90", "#d9a2f0", "#9d9df5"],
    ),
    "light": dict(
        window="#e6e8ec", well="#f4f5f7", gridMinor="#e3e6ea", gridMajor="#cfd4da",
        zeroLine="#7f8791", axisText="#4a525c", text="#14181d", textDim="#5f6873",
        accent="#0d7f72", caution="#9a6700", alarm="#c62828", bypass="#6b46c1",
        level="#1a7f4b", preFill="#4a525c", postLine="#14181d", peak="#9a6700",
        nodeFace="#f4f5f7", border="#a9b0b8", callout="#b5471c",
        bands=["#1f6fb0", "#1a7f4b", "#4d7a0a", "#9a6700", "#b5471c", "#b0345a", "#8e3fb5", "#4a4fc0"],
    ),
}
FONT = "font-family=\"DejaVu Sans, sans-serif\""


def hz_to_x(f, w):
    return w * math.log(f / 20.0) / math.log(1000.0)


def pts(p):
    return " ".join("%.1f,%.1f" % q for q in p)


class Doc:
    def __init__(self, w, h, t):
        self.w, self.h, self.t, self.s = w, h, t, []
        self.add('<rect width="%d" height="%d" fill="%s"/>' % (w, h, t["window"]))

    def add(self, x):
        self.s.append(x)

    def text(self, x, y, s, size=10, fill=None, anchor="start", weight="normal"):
        fill = fill or self.t["axisText"]
        self.add('<text x="%.1f" y="%.1f" font-size="%d" fill="%s" text-anchor="%s" font-weight="%s" %s>%s</text>'
                 % (x, y, size, fill, anchor, weight, FONT, s))

    def note(self, label, x, y, dx=16, dy=-16):
        self.notes = getattr(self, "notes", [])
        self.notes.append((label, x, y, dx, dy))

    def flush_notes(self, cx, y0, step):
        # short leader to a badge beside the target; the legend repeats the numbers
        for i, (label, x, y, dx, dy) in enumerate(self.notes):
            self.callout(i + 1, x, y, x + dx, y + dy)
            ly = y0 + i * step
            self.add('<circle cx="%.1f" cy="%.1f" r="9" fill="%s"/>' % (cx, ly, self.t["callout"]))
            self.text(cx, ly + 4, str(i + 1), 11, self.t["window"], "middle", "bold")
            self.text(cx + 16, ly + 4, label, 10, self.t["text"])

    def callout(self, n, x, y, tx, ty):
        c = self.t["callout"]
        self.add('<line x1="%.1f" y1="%.1f" x2="%.1f" y2="%.1f" stroke="%s" stroke-width="1"/>' % (x, y, tx, ty, c))
        self.add('<circle cx="%.1f" cy="%.1f" r="9" fill="%s"/>' % (tx, ty, c))
        self.text(tx, ty + 4, str(n), 11, self.t["window"], "middle", "bold")

    def save(self, name):
        svg = ('<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 %d %d">%s</svg>'
               % (self.w, self.h, self.w, self.h, "".join(self.s)))
        path = os.path.join(OUT, name + ".svg")
        with open(path, "w") as f:
            f.write(svg)
        subprocess.run(["rsvg-convert", "-z", "2", "-o", os.path.join(OUT, name + ".png"), path], check=True)


def peaking(f0, g, q):
    bw = 0.9 / q
    return lambda f: g * math.exp(-(math.log(f / f0) / bw) ** 2)


BANDS = [  # f0, gain dB, Q  (a high-pass shelf-ish dip, a bump, a scoop, a presence lift)
    (90.0, -4.0, 1.2), (320.0, -3.0, 1.6), (1100.0, 5.0, 1.1), (6500.0, 3.5, 0.8)]


def eq_view(d, ox, oy, t, notes=True, selected=2, bypassed=3):
    """FrequencyResponseView, 560 x 240 at 1x. Plot 516 x 216, +-18 dB."""
    L, T, PW, PH = 40, 6, 516, 216
    d.add('<g transform="translate(%d,%d)">' % (ox, oy))
    d.add('<rect x="%d" y="%d" width="%d" height="%d" rx="3" fill="%s" stroke="%s"/>' % (L, T, PW, PH, t["well"], t["border"]))
    d.add('<clipPath id="pc"><rect x="%d" y="%d" width="%d" height="%d"/></clipPath>' % (L, T, PW, PH))
    # grid: minor decades 2..9, major 100/1k/10k, 6 dB horizontals
    for dec in (10, 100, 1000):
        for m in range(1, 10):
            f = dec * m
            if f < 20 or f > 20000:
                continue
            x = L + hz_to_x(f, PW)
            major = m == 1
            d.add('<line x1="%.1f" y1="%d" x2="%.1f" y2="%d" stroke="%s" stroke-width="1"/>'
                  % (x, T, x, T + PH, t["gridMajor"] if major else t["gridMinor"]))
    for db in range(-18, 19, 6):
        y = T + PH / 2 - db * 6
        col = t["zeroLine"] if db == 0 else t["gridMajor"]
        d.add('<line x1="%d" y1="%.1f" x2="%d" y2="%.1f" stroke="%s" stroke-width="1"/>' % (L, y, L + PW, y, col))
        d.text(L - 6, y + 3.5, ("%+d" % db) if db else "0", 10, anchor="end")
    for f, lab in ((20, "20"), (50, "50"), (100, "100"), (200, "200"), (500, "500"), (1000, "1k"),
                   (2000, "2k"), (5000, "5k"), (10000, "10k"), (20000, "20k")):
        x = L + hz_to_x(f, PW)
        d.text(min(x, L + PW - 8), T + PH + 13, lab, 10, anchor="middle")
    d.text(10, T + 8, "dB", 9, t["textDim"], "middle")
    # spectrum 96 bins: pre fill + post outline
    rnd = random.Random(7)
    pre, post = [], []
    for i in range(96):
        f = 20 * 1000 ** ((i + .5) / 96)
        base = -34 - 9.5 * math.log2(f / 100.0) / 1.0 * 0.55 - 6 * (f < 40)
        n = rnd.uniform(-2.2, 2.2)
        g = sum(peaking(b[0], b[1], b[2])(f) for b in BANDS)
        x = L + hz_to_x(f, PW)
        for lst, lv in ((pre, base + n), (post, base + n + g)):
            lst.append((x, T + PH * (-12 - lv) / 72.0 * 1.0 + 0))
    # overlay range -84..-12 dBFS over the plot height, top = -12
    clip = lambda p: [(x, min(max(y, T), T + PH)) for x, y in p]
    pre, post = clip(pre), clip(post)
    d.add('<g clip-path="url(#pc)">')
    d.add('<polygon points="%s %.1f,%d %.1f,%d" fill="%s" fill-opacity="0.18"/>'
          % (pts(pre), pre[-1][0], T + PH, pre[0][0], T + PH, t["preFill"]))
    d.add('<polyline points="%s" fill="none" stroke="%s" stroke-opacity="0.7" stroke-width="1"/>' % (pts(post), t["postLine"]))
    # curves on the 128 telemetry points
    F = [20 * 1000 ** (i / 127.0) for i in range(128)]
    X = [L + hz_to_x(f, PW) for f in F]
    zero = T + PH / 2
    sumdb = [sum(peaking(*b)(f) for b in BANDS) for f in F]
    for k, b in enumerate(BANDS):
        c = t["bands"][k]
        cur = [(x, zero - peaking(*b)(f) * 6) for x, f in zip(X, F)]
        sel = k == selected
        if sel:
            d.add('<polygon points="%s %.1f,%.1f %.1f,%.1f" fill="%s" fill-opacity="0.12"/>'
                  % (pts(cur), X[-1], zero, X[0], zero, c))
        d.add('<polyline points="%s" fill="none" stroke="%s" stroke-opacity="%s" stroke-width="%s"%s/>'
              % (pts(cur), c, "1" if sel else "0.55", "1.5" if sel else "1",
                 ' stroke-dasharray="3 3"' if k == bypassed else ""))
    cs = [(x, zero - g * 6) for x, g in zip(X, sumdb)]
    d.add('<polygon points="%s %.1f,%.1f %.1f,%.1f" fill="%s" fill-opacity="0.10"/>' % (pts(cs), X[-1], zero, X[0], zero, t["accent"]))
    d.add('<polyline points="%s" fill="none" stroke="%s" stroke-width="2" stroke-linejoin="round"/>' % (pts(cs), t["accent"]))
    d.add('</g>')
    # nodes sit on their own band curve at (f0, gain)
    for k, (f0, g, q) in enumerate(BANDS):
        nx, ny = L + hz_to_x(f0, PW), zero - g * 6
        c = t["bands"][k]
        if k == bypassed:
            d.add('<circle cx="%.1f" cy="%.1f" r="6" fill="%s" stroke="%s" stroke-width="1.5" stroke-dasharray="2 2"/>' % (nx, ny, t["nodeFace"], t["bypass"]))
        elif k == selected:
            d.add('<circle cx="%.1f" cy="%.1f" r="10" fill="none" stroke="%s" stroke-opacity="0.5" stroke-width="2"/>' % (nx, ny, c))
            d.add('<circle cx="%.1f" cy="%.1f" r="6" fill="%s" stroke="%s" stroke-width="2"/>' % (nx, ny, c, t["text"]))
        else:
            d.add('<circle cx="%.1f" cy="%.1f" r="6" fill="%s" stroke="%s" stroke-width="2"/>' % (nx, ny, t["nodeFace"], c))
        d.text(nx, ny - 12 if g >= 0 else ny + 20, str(k + 1), 9, t["text"], "middle", "bold")
    # readout tooltip for the selected node
    f0, g, q = BANDS[selected]
    nx, ny = L + hz_to_x(f0, PW), zero - g * 6
    d.add('<rect x="%.1f" y="%.1f" width="104" height="18" rx="3" fill="%s" stroke="%s"/>' % (nx + 16, ny - 34, t["window"], t["border"]))
    d.text(nx + 22, ny - 21, "1.10 kHz  +5.0 dB", 10, t["text"])
    d.add('</g>')
    return L, T, PW, PH


def eq_sheet(tn):
    t = THEMES[tn]
    d = Doc(840, 330, t)
    d.text(20, 24, "FrequencyResponseView - compact editor, 560 x 240 px at 1x (%s theme)" % tn, 12, t["text"], weight="bold")
    ox, oy = 20, 40
    eq_view(d, ox, oy, t)
    for lab, x, y, dx, dy in (("grid (decades, 6 dB)", 160, 46, 0, 0), ("scales (dB, Hz)", 30, 166, -2, -2),
                              ("sum curve", 560, 82, -14, -22), ("selected band curve + fill", 255, 120, 0, 28),
                              ("node, 12 px", 291, 84, -34, -24), ("pre spectrum fill", 120, 170, 0, 20),
                              ("post spectrum line", 80, 120, -4, -26), ("bypassed node, dashed", 467, 93, 30, 8),
                              ("drag readout", 440, 50, 20, -4)):
        d.note(lab, ox + x, oy + y, dx, dy)
    d.flush_notes(ox + 596, oy + 24, 28)
    d.save("response-graphs-eq-" + tn)


def transfer_view(d, ox, oy, t):
    """TransferCurveView 212 x 200. Plot 180 x 180, -60..0 dB both axes, 3 px/dB."""
    L, T, S = 26, 6, 180
    thr, ratio, knee, din = -24.0, 4.0, 6.0, -16.0
    d.add('<g transform="translate(%d,%d)">' % (ox, oy))
    d.add('<rect x="%d" y="%d" width="%d" height="%d" rx="3" fill="%s" stroke="%s"/>' % (L, T, S, S, t["well"], t["border"]))
    X = lambda db: L + (db + 60) * 3
    Y = lambda db: T - db * 3
    for db in range(-60, 1, 12):
        d.add('<line x1="%d" y1="%d" x2="%d" y2="%d" stroke="%s"/>' % (X(db), T, X(db), T + S, t["gridMajor"]))
        d.add('<line x1="%d" y1="%d" x2="%d" y2="%d" stroke="%s"/>' % (L, Y(db), L + S, Y(db), t["gridMajor"]))
        d.text(L - 4, Y(db) + 3.5, str(db) if db else "0", 9, anchor="end")
        d.text(X(db), T + S + 12, str(db) if db else "0", 9, anchor="middle")

    def out(x):
        if x < thr - knee / 2:
            return x
        if x > thr + knee / 2:
            return thr + (x - thr) / ratio
        u = x - (thr - knee / 2)
        return x + (1 / ratio - 1) * u * u / (2 * knee)
    # knee band
    d.add('<rect x="%.1f" y="%d" width="%.1f" height="%d" fill="%s" fill-opacity="0.08"/>'
          % (X(thr - knee / 2), T, knee * 3, S, t["caution"]))
    # unity diagonal, dotted
    d.add('<line x1="%d" y1="%d" x2="%d" y2="%d" stroke="%s" stroke-dasharray="1 3" stroke-width="1.5"/>' % (L, T + S, L + S, T, t["textDim"]))
    xs = [i * 60 / 127.0 - 60 for i in range(128)]
    cur = [(X(x), Y(out(x))) for x in xs]
    # GR area between unity and curve
    uni = [(X(x), Y(x)) for x in reversed(xs)]
    d.add('<polygon points="%s %s" fill="%s" fill-opacity="0.16"/>' % (pts(cur), pts(uni), t["caution"]))
    d.add('<polyline points="%s" fill="none" stroke="%s" stroke-width="2"/>' % (pts(cur), t["accent"]))
    # threshold line + handle
    d.add('<line x1="%.1f" y1="%d" x2="%.1f" y2="%d" stroke="%s" stroke-dasharray="4 3" stroke-width="1.5"/>' % (X(thr), T, X(thr), T + S, t["caution"]))
    hx = X(thr)
    d.add('<polygon points="%.1f,%d %.1f,%d %.1f,%d" fill="%s" stroke="%s"/>' % (hx - 6, T + S - 1, hx + 6, T + S - 1, hx, T + S - 11, t["caution"], t["window"]))
    # level dot with feed lines
    dout = out(din)
    d.add('<line x1="%.1f" y1="%.1f" x2="%.1f" y2="%d" stroke="%s" stroke-dasharray="2 2" stroke-opacity="0.8"/>' % (X(din), Y(dout), X(din), T + S, t["level"]))
    d.add('<line x1="%.1f" y1="%.1f" x2="%d" y2="%.1f" stroke="%s" stroke-dasharray="2 2" stroke-opacity="0.8"/>' % (X(din), Y(dout), L, Y(dout), t["level"]))
    d.add('<circle cx="%.1f" cy="%.1f" r="5" fill="%s" stroke="%s" stroke-width="1.5"/>' % (X(din), Y(dout), t["level"], t["text"]))
    d.add('</g>')
    return dict(thr=(ox + X(thr), oy + T + S - 6), dot=(ox + X(din), oy + Y(dout)), curve=(ox + X(-40), oy + Y(out(-40))),
                knee=(ox + X(thr), oy + T + 40), diag=(ox + X(-50), oy + Y(-50)), area=(ox + X(-10), oy + Y(-12)))


def gr_meter(d, ox, oy, t, gr=7.5):
    """GainReductionMeter 44 x 200: 14 px bar, 0 at the top, 24 dB, 7.5 px/dB, grows downward."""
    d.add('<g transform="translate(%d,%d)">' % (ox, oy))
    d.add('<rect x="4" y="6" width="14" height="180" rx="2" fill="%s" stroke="%s"/>' % (t["well"], t["border"]))
    d.add('<rect x="5" y="7" width="12" height="%.1f" fill="%s"/>' % (gr * 7.5, t["caution"]))
    for db in (0, 3, 6, 10, 15, 20, 24):
        y = 6 + db * 7.5
        d.add('<line x1="18" y1="%.1f" x2="23" y2="%.1f" stroke="%s"/>' % (y, y, t["axisText"]))
        d.text(26, y + 3.5, str(db), 9)
    # peak-hold tick
    d.add('<line x1="3" y1="%.1f" x2="19" y2="%.1f" stroke="%s" stroke-width="2"/>' % (6 + 10.5 * 7.5, 6 + 10.5 * 7.5, t["text"]))
    d.text(11, 200, "GR", 9, t["textDim"], "middle")
    d.add('</g>')


def gr_history(d, ox, oy, t):
    """GainReductionHistory 240 x 72: 120 points at 2 px, 4 s, 0..24 dB (2.5 px/dB), newest right."""
    d.add('<g transform="translate(%d,%d)">' % (ox, oy))
    d.add('<rect x="0" y="0" width="240" height="60" rx="3" fill="%s" stroke="%s"/>' % (t["well"], t["border"]))
    for db in (6, 12, 18):
        d.add('<line x1="0" y1="%.1f" x2="240" y2="%.1f" stroke="%s"/>' % (db * 2.5, db * 2.5, t["gridMajor"]))
    for s in (1, 2, 3):
        d.add('<line x1="%d" y1="0" x2="%d" y2="60" stroke="%s"/>' % (s * 60, s * 60, t["gridMinor"]))
    rnd = random.Random(3)
    v, p = 0.0, []
    for i in range(120):
        hit = (i % 15) in (2, 3)
        tgt = rnd.uniform(8, 13) if hit else 1.0
        v += (tgt - v) * (0.55 if tgt > v else 0.18)
        p.append((i * 2 + 1, v * 2.5))
    d.add('<polygon points="1,0 %s %.1f,0" fill="%s" fill-opacity="0.35"/>' % (pts(p), p[-1][0], t["caution"]))
    d.add('<polyline points="%s" fill="none" stroke="%s" stroke-width="1.5"/>' % (pts(p), t["caution"]))
    d.text(0, 71, "-4 s", 9, anchor="start")
    d.text(240, 71, "now", 9, anchor="end")
    d.text(120, 71, "GR 0..24 dB", 9, t["textDim"], "middle")
    d.add('</g>')


def dyn_sheet(tn):
    t = THEMES[tn]
    d = Doc(840, 330, t)
    d.text(20, 24, "Dynamics views at 1x (%s): transfer 212x200, GR meter 44x200, GR history 240x72" % tn, 12, t["text"], weight="bold")
    c = transfer_view(d, 20, 50, t)
    gr_meter(d, 250, 50, t)
    gr_history(d, 320, 50, t)
    for lab, p, dx, dy in (("threshold line + handle", c["thr"], -20, -4), ("knee band", c["knee"], 24, 0),
                           ("transfer curve", c["curve"], 14, 14), ("live level dot", c["dot"], 18, 16),
                           ("GR area", c["area"], 0, 0), ("unity diagonal", c["diag"], -24, -14),
                           ("GR meter + peak tick", (270, 120), 0, 0), ("GR history, 120 pts", (440, 85), 0, 0)):
        d.note(lab, p[0], p[1], dx, dy)
    d.flush_notes(600, 70, 30)
    d.text(20, 290, "Compact dynamics row: view left, GR meter, then history (right of it).", 10, t["textDim"])
    d.save("response-graphs-dynamics-" + tn)


def analyzer(d, ox, oy, t, stale=False):
    """SpectrumAnalyzer 560 x 120 standalone: 96 bins, -96..0 dBFS, peak hold."""
    L, T, PW, PH = 40, 6, 516, 96
    d.add('<g transform="translate(%d,%d)">' % (ox, oy))
    d.add('<rect x="%d" y="%d" width="%d" height="%d" rx="3" fill="%s" stroke="%s"/>' % (L, T, PW, PH, t["well"], t["border"]))
    for db in (-24, -48, -72):
        y = T + (-db) / 96.0 * PH
        d.add('<line x1="%d" y1="%.1f" x2="%d" y2="%.1f" stroke="%s"/>' % (L, y, L + PW, y, t["gridMajor"]))
        d.text(L - 6, y + 3.5, str(db), 9, anchor="end")
    for f in (100, 1000, 10000):
        x = L + hz_to_x(f, PW)
        d.add('<line x1="%.1f" y1="%d" x2="%.1f" y2="%d" stroke="%s"/>' % (x, T, x, T + PH, t["gridMajor"]))
        d.text(x, T + PH + 12, {100: "100", 1000: "1k", 10000: "10k"}[f], 9, anchor="middle")
    rnd = random.Random(11)
    bw = PW / 96.0
    cur, peak = [], []
    for i in range(96):
        f = 20 * 1000 ** ((i + .5) / 96)
        lv = -30 - 11 * math.log2(f / 100.0) * 0.6 + rnd.uniform(-3, 3)
        cur.append((L + (i + .5) * bw, T + min(max(-lv, 0), 96) / 96.0 * PH))
        peak.append((L + (i + .5) * bw, T + min(max(-lv - rnd.uniform(3, 9), 0), 96) / 96.0 * PH))
    col = t["caution"] if stale else t["accent"]
    d.add('<polygon points="%.1f,%d %s %.1f,%d" fill="%s" fill-opacity="%s"/>' % (cur[0][0], T + PH, pts(cur), cur[-1][0], T + PH, col, "0.12" if stale else "0.28"))
    d.add('<polyline points="%s" fill="none" stroke="%s" stroke-width="1.5" stroke-opacity="%s"/>' % (pts(cur), col, "0.5" if stale else "1"))
    d.add('<polyline points="%s" fill="none" stroke="%s" stroke-width="1" stroke-dasharray="2 2"/>' % (pts(peak), t["peak"]))
    if stale:
        d.add('<rect x="%d" y="%d" width="110" height="20" rx="3" fill="%s" stroke="%s"/>' % (L + PW / 2 - 55, T + PH / 2 - 14, t["window"], t["border"]))
        d.text(L + PW / 2, T + PH / 2, "no signal data", 11, t["text"], "middle")
    d.add('</g>')


def parts_sheet(tn):
    t = THEMES[tn]
    d = Doc(780, 450, t)
    d.text(20, 24, "Node states and SpectrumAnalyzer (%s)" % tn, 12, t["text"], weight="bold")
    states = ["idle", "hover", "selected", "dragging", "bypassed", "disabled"]
    for i, s in enumerate(states):
        cx, cy = 60 + i * 120, 80
        c = t["bands"][2]
        d.add('<rect x="%d" y="%d" width="24" height="24" fill="none" stroke="%s" stroke-dasharray="2 2" stroke-opacity="0.6"/>' % (cx - 12, cy - 12, t["callout"]))
        if s == "idle":
            d.add('<circle cx="%d" cy="%d" r="6" fill="%s" stroke="%s" stroke-width="2"/>' % (cx, cy, t["nodeFace"], c))
        elif s == "hover":
            d.add('<circle cx="%d" cy="%d" r="9" fill="%s" fill-opacity="0.25"/>' % (cx, cy, c))
            d.add('<circle cx="%d" cy="%d" r="6" fill="%s" stroke="%s" stroke-width="2"/>' % (cx, cy, t["nodeFace"], c))
        elif s == "selected":
            d.add('<circle cx="%d" cy="%d" r="10" fill="none" stroke="%s" stroke-opacity="0.5" stroke-width="2"/>' % (cx, cy, c))
            d.add('<circle cx="%d" cy="%d" r="6" fill="%s" stroke="%s" stroke-width="2"/>' % (cx, cy, c, t["text"]))
        elif s == "dragging":
            d.add('<circle cx="%d" cy="%d" r="10" fill="none" stroke="%s" stroke-width="2"/>' % (cx, cy, t["accent"]))
            d.add('<circle cx="%d" cy="%d" r="7" fill="%s" stroke="%s" stroke-width="2"/>' % (cx, cy, c, t["text"]))
        elif s == "bypassed":
            d.add('<circle cx="%d" cy="%d" r="6" fill="%s" stroke="%s" stroke-width="1.5" stroke-dasharray="2 2"/>' % (cx, cy, t["nodeFace"], t["bypass"]))
        else:
            d.add('<circle cx="%d" cy="%d" r="6" fill="none" stroke="%s" stroke-width="1.5" stroke-opacity="0.5"/>' % (cx, cy, t["textDim"]))
        d.text(cx, cy + 34, s, 10, t["text"], "middle")
    d.text(20, 134, "Node: 12 px visible, 24 x 24 px hit area (dashed). Selected adds a 20 px halo; dragging shows the readout and a 7 px core.", 10, t["textDim"])
    d.text(20, 170, "SpectrumAnalyzer, live", 11, t["text"], weight="bold")
    analyzer(d, 20, 176, t)
    d.text(20, 316, "SpectrumAnalyzer, stale (no frame for 500 ms): colour turns caution, opacity halves, label shown", 11, t["text"], weight="bold")
    analyzer(d, 20, 324, t, stale=True)
    d.add('<line x1="640" y1="215" x2="680" y2="215" stroke="%s" stroke-dasharray="2 2"/>' % t["peak"])
    d.text(686, 219, "peak hold", 10, t["text"])
    d.save("response-graphs-parts-" + tn)


if __name__ == "__main__":
    for tn in THEMES:
        eq_sheet(tn)
        dyn_sheet(tn)
        parts_sheet(tn)
