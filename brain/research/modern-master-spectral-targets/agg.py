import sys, json, glob, math, os
sys.path.append("/home/alexandre/.local/lib/python3.14/site-packages")
import numpy as np
S = '/tmp/claude-1000/s/082130106640/scratchpad/'
sel = {int(x['id']): x for x in json.load(open(S + 'meta_x/selection2.json'))}
def grp(g): return 'soul' if g.startswith('soul') else g
R = {}
for f in glob.glob(S + 'res/*.json'):
    tid = int(os.path.basename(f).split('_')[-1].split('.')[0]); d = json.load(open(f)); d['id'] = tid
    d['group'] = grp(sel[tid]['group']); R[tid] = d
c = np.array(R[next(iter(R))]['band_hz'])
def slope(db):
    m = (c >= 100) & (c <= 10000); x = np.log2(c[m]); y = np.asarray(db)[m]
    return float(((x - x.mean()) * (y - y.mean())).sum() / ((x - x.mean()) ** 2).sum())
def curve(hz, db, f):
    return float(np.interp(np.log(f), np.log(hz), db))
prof = json.load(open('/mnt/dados/source/sonora/plugins/native/finisher/data/profiles_master.json'))['profiles']
P = {}
for p in prof:
    lo, hi = p['band_hz']; on = (c >= lo) & (c <= hi)
    t = np.array([curve(p['spectrum']['hz'], p['spectrum']['db'], f) for f in c])
    t = t - t[on].mean(); t[~on] = np.nan
    P[p['id']] = (t, slope(np.nan_to_num(t)), (lo, hi))
out = {}
def summ(name, ids):
    sh = np.array([R[i]['shape'] for i in ids]); sl = np.array([R[i]['slope_re_pink_db_oct'] for i in ids])
    pl = np.array([R[i]['pestana_loglog_slope'] for i in ids]); lu = np.array([R[i]['lufs'] for i in ids if R[i]['lufs'] is not None])
    sd = np.array([R[i]['side_minus_mid_db'] for i in ids])
    out[name] = dict(n=len(ids), mean=sh.mean(0), std=sh.std(0, ddof=1), slope=(sl.mean(), sl.std(ddof=1), np.median(sl)),
                     pest=(pl.mean(), pl.std(ddof=1)), lufs=(lu.mean(), lu.std(ddof=1), lu.min(), lu.max()), side=sd.mean(0))
names = ['rock', 'electronic', 'folk', 'pop', 'soul', 'hiphop']
for g in names: summ(g, [i for i in R if R[i]['group'] == g])
summ('all', list(R))
summ('loud(>=-11)', [i for i in R if R[i]['lufs'] is not None and R[i]['lufs'] >= -11])
summ('quiet(<-11)', [i for i in R if R[i]['lufs'] is not None and R[i]['lufs'] < -11])
np.set_printoptions(linewidth=250, precision=1, suppress=True)
print('centres', np.round(c, 0))
for k, v in out.items():
    print(f"\n{k} n={v['n']} slope re pink {v['slope'][0]:.2f} +- {v['slope'][1]:.2f} (median {v['slope'][2]:.2f}) dB/oct; Pestana loglog {v['pest'][0]:.3f} +- {v['pest'][1]:.3f}; LUFS {v['lufs'][0]:.1f}+-{v['lufs'][1]:.1f} [{v['lufs'][2]:.1f},{v['lufs'][3]:.1f}]")
    print(' mean', v['mean']); print(' std ', v['std']); print(' side-mid', v['side'])
print('\nPROFILES current: slope re pink 100-10k, shape')
for k, (t, s, b) in P.items():
    print(k, round(s, 2), b); print(' ', t)
pairs = [('rock', 'rock'), ('electronic', 'electronic'), ('folk', 'acoustic'), ('pop', 'balanced'), ('soul', 'warm'), ('hiphop', 'bright'), ('pop', 'bright'), ('all', 'balanced')]
print('\nDIFFS corpus mean - current target (dB), rms / max over profile band range')
for g, p in pairs:
    t, s, b = P[p]; m = ~np.isnan(t); d = out[g]['mean'][m] - t[m]
    # re-normalise corpus shape over the same band range
    cm = out[g]['mean'][m]; cm = cm - cm.mean(); d = cm - t[m]
    print(f"{g:11s}->{p:10s} rms {np.sqrt((d**2).mean()):5.2f} max {np.abs(d).max():5.2f}  slope corpus {out[g]['slope'][0]:.2f} vs target {s:.2f}  diff by band", np.round(d, 1))
json.dump({k: {kk: (vv.tolist() if hasattr(vv, 'tolist') else vv) for kk, vv in v.items()} for k, v in out.items()}, open(S + 'agg.json', 'w'))
# per-track slope listing percentiles
for g in names + ['all']:
    ids = list(R) if g == 'all' else [i for i in R if R[i]['group'] == g]
    s = np.array([R[i]['slope_re_pink_db_oct'] for i in ids]); print(g, 'slope pct 10/25/50/75/90', np.round(np.percentile(s, [10, 25, 50, 75, 90]), 2))
