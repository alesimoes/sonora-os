import sys, json, glob, os
sys.path.append("/home/alexandre/.local/lib/python3.14/site-packages")
import numpy as np
S='/tmp/claude-1000/s/082130106640/scratchpad/'
sel={int(x['id']):x for x in json.load(open(S+'meta_x/selection2.json'))}
A=[];B=[];C=[];L=[]
for f in glob.glob(S+'res/*.json'):
    d=json.load(open(f)); c=np.array(d['band_hz']); db=np.array(d['db_re_pink'])
    fl=100*2**(np.arange(0,6.64*6+1)/6); fl=fl[fl<=10000.01]
    y=np.interp(np.log(fl),np.log(c),db); x=np.log2(fl)
    A.append(float(((x-x.mean())*(y-y.mean())).sum()/((x-x.mean())**2).sum()))
    B.append(d['slope_re_pink_db_oct']); C.append(d['pestana_loglog_slope']*6.0206+3.0103); L.append(d['lufs'])
A,B,C,L=map(np.array,(A,B,C,L))
print('mean slope re pink: 1/6-oct log-spaced regression %.2f | ERB band centres %.2f | Pestana-style linear bins %.2f'%(A.mean(),B.mean(),C.mean()))
m=L>=-11
print('loud subset: %.2f %.2f %.2f'%(A[m].mean(),B[m].mean(),C[m].mean()))
print('mean diff linear-bin minus log-spaced: %.2f +- %.2f'%((C-A).mean(),(C-A).std()))
