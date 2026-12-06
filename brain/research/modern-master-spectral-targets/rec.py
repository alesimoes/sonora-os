import sys, json, itertools, math
sys.path.append("/home/alexandre/.local/lib/python3.14/site-packages")
import numpy as np
prof={p['id']:p for p in json.load(open('/mnt/dados/source/sonora/plugins/native/finisher/data/profiles_master.json'))['profiles']}
def erb(h): return 21.4*np.log10(1+0.00437*h)
def inv(e): return (10**(e/21.4)-1)/0.00437
C=inv(erb(30)+(erb(16000)-erb(30))*np.arange(24)/23); C[0]=30; C[-1]=16000
def shape(hz,db,lo,hi):
    t=np.interp(np.log(C),np.log(hz),db); on=(C>=lo)&(C<=hi); t=t-t[on].mean(); t[~on]=np.nan; return t
def slope(hz,db):
    f=100*2**(np.arange(0,40)/6); f=f[f<=10000.01]; y=np.interp(np.log(f),np.log(hz),db); x=np.log2(f)
    return ((x-x.mean())*(y-y.mean())).sum()/((x-x.mean())**2).sum()
# target slope (1/6-oct log regression, re pink, dB/oct) = corpus@-9LUFS (ERB-centre regression) + 0.25 (method offset), shrunk 0.7/0.3 towards current
corpus={'balanced':-2.02,'rock':-2.31,'acoustic':-3.7,'warm':-3.7,'bright':-1.28,'electronic':-2.81}
override={'balanced':-2.0,'rock':-2.4,'warm':-3.2,'bright':-1.3,'electronic':-1.6,'acoustic':-3.9}  # judgement, see note
res={}
for k,p in prof.items():
    hz=np.array(p['spectrum']['hz'],float); db=np.array(p['spectrum']['db'],float)
    cur=slope(hz,db)
    tgt=override.get(k, 0.7*(corpus[k]+0.25)+0.3*cur)
    d=tgt-cur
    new=db+np.where(hz>=100,d*np.log2(np.maximum(hz,100)/100),0)
    res[k]=dict(cur=cur,tgt=tgt,d=d,new=np.round(new,1).tolist(),hz=hz.tolist(),band=p['band_hz'])
    print(k,'slope cur %.2f -> %.2f (delta %+.2f) points %s'%(cur,slope(hz,new),d,np.round(new,1).tolist()))
def pair(get):
    out={}
    for a,b in itertools.combinations(prof,2):
        lo=max(res[a]['band'][0],res[b]['band'][0]); hi=min(res[a]['band'][1],res[b]['band'][1])
        sa=shape(np.array(res[a]['hz']),np.array(get(a)),lo,hi); sb=shape(np.array(res[b]['hz']),np.array(get(b)),lo,hi)
        m=~np.isnan(sa)&~np.isnan(sb); d=sa[m]-sb[m]; out[(a,b)]=(math.sqrt((d**2).mean()),abs(d).max())
    return out
cur=pair(lambda k:prof[k]['spectrum']['db']); new=pair(lambda k:res[k]['new'])
print('\npair  current rms/max  recommended rms/max')
for k in cur: print('%-22s %.2f/%.2f   %.2f/%.2f'%('-'.join(k),*cur[k],*new[k]))
print('min rms cur %.2f new %.2f ; min max cur %.2f new %.2f'%(min(v[0] for v in cur.values()),min(v[0] for v in new.values()),min(v[1] for v in cur.values()),min(v[1] for v in new.values())))
# at -1.5 dB/oct source, shift at 8 kHz for balanced: shape value at 8k vs 1k centre etc.
for k in ('balanced',):
    for lab,get in (('cur',lambda: prof[k]['spectrum']['db']),('new',lambda: res[k]['new'])):
        s=shape(np.array(res[k]['hz']),np.array(get()),40,16000); i=np.argmin(abs(C-7673)); print(k,lab,'shape @7.7k %.1f dB, slope re pink %.2f'%(s[i],slope(np.array(res[k]['hz']),np.array(get()))))
json.dump({k:{'hz':v['hz'],'db':v['new'],'slope_old':v['cur'],'slope_new':v['tgt']} for k,v in res.items()},open('/tmp/claude-1000/s/082130106640/scratchpad/rec.json','w'))
