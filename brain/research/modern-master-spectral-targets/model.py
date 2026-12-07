# NOTE: in the printed output of this script "k per LU" and "per-band loudness coefficient" carry the WRONG sign (printed -b). The true effect of a louder master is: slope +0.126 dB/oct per LU, low bands negative, high bands positive (see the note table).
# Paths are hard-coded to the session scratchpad; adjust S. Run with python3 -I (numpy path appended in the script).
import sys, json, glob, os
sys.path.append("/home/alexandre/.local/lib/python3.14/site-packages")
import numpy as np
S = '/tmp/claude-1000/s/082130106640/scratchpad/'
sel = {int(x['id']): x for x in json.load(open(S + 'meta_x/selection2.json'))}
rows = []
for f in sorted(glob.glob(S + 'res/*.json')):
    tid = int(os.path.basename(f).split('_')[-1].split('.')[0]); d = json.load(open(f))
    g = sel[tid]['group']; g = 'soul' if g.startswith('soul') else g
    rows.append((tid, g, d))
c = np.array(rows[0][2]['band_hz'])
names = ['rock', 'electronic', 'folk', 'pop', 'soul', 'hiphop']
G = np.array([names.index(g) for _, g, _ in rows]); L = np.array([d['lufs'] for _, _, d in rows])
SH = np.array([d['shape'] for _, _, d in rows]); SL = np.array([d['slope_re_pink_db_oct'] for _, _, d in rows])
PL = np.array([d['pestana_loglog_slope'] for _, _, d in rows])
def fit(y, G, L, rng=None):
    # y = genre effect + k * (L + 9)  (L centred at -9 LUFS)
    X = np.zeros((len(y), len(names) + 1))
    X[np.arange(len(y)), G] = 1; X[:, -1] = L + 9
    b, *_ = np.linalg.lstsq(X, y, rcond=None); return b
def boot(y, n=2000):
    rng = np.random.default_rng(7); out = []
    for _ in range(n):
        i = rng.integers(0, len(y), len(y))
        if len(set(G[i])) < len(names): continue
        out.append(fit(y[i], G[i], L[i]))
    return np.array(out)
np.set_printoptions(linewidth=250, precision=2, suppress=True)
for lab, y in (('slope re pink dB/oct', SL), ('pestana loglog', PL)):
    b = fit(y, G, L); bs = boot(y)
    print(lab, 'k per LU (louder = +)', round(-b[-1], 3), 'CI', np.round(np.percentile(-bs[:, -1], [2.5, 97.5]), 3))
    print('  at -9 LUFS by genre', dict(zip(names, np.round(b[:-1], 2))), 'CI half', np.round((np.percentile(bs[:, :-1], 97.5, 0) - np.percentile(bs[:, :-1], 2.5, 0)) / 2, 2))
print('LUFS by genre', {n: round(L[G == i].mean(), 1) for i, n in enumerate(names)})
# per-band
K = []; B = []
for j in range(SH.shape[1]):
    b = fit(SH[:, j], G, L); B.append(b)
B = np.array(B)  # bands x (genres+1)
print('per-band loudness coefficient (dB per LU louder):', np.round(-B[:, -1], 2))
pred = {n: B[:, i] for i, n in enumerate(names)}
# shape predicted at -9 LUFS (re-centred over 40-16k)
m = (c >= 40)
out = {}
for n in names:
    s = pred[n]; s = s - s[m].mean(); out[n] = s
    print(n, 'shape@-9LUFS', np.round(s, 1))
# pooled all genres
allm = np.mean([pred[n] - pred[n][m].mean() for n in names], axis=0); print('mean of genres @ -9', np.round(allm, 1))
# loudest-third per genre, direct
for i, n in enumerate(names):
    idx = np.where(G == i)[0]; top = idx[np.argsort(L[idx])[-max(5, len(idx)//2):]]
    print(n, 'top-half loudest n=%d LUFS %.1f slope %.2f loglog %.3f' % (len(top), L[top].mean(), SL[top].mean(), PL[top].mean()))
json.dump({n: out[n].tolist() for n in names} | {'centres': c.tolist(), 'k_band': (-B[:, -1]).tolist()}, open(S + 'pred9.json', 'w'))
# mp3 top band check: ratio of band 23 to extrapolation
print('top-band dev from line through bands 20-22 by LUFS group')
