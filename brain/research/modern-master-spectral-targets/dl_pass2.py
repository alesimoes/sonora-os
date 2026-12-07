import io, json, os, random, sys, zipfile, urllib.request, re
BASE = 'https://os.unil.cloud.switch.ch/fma/'
class Remote(io.RawIOBase):
    def __init__(s, url):
        s.url = url; s.pos = 0
        rq = urllib.request.Request(url, method='HEAD')
        s.size = int(urllib.request.urlopen(rq, timeout=60).headers['Content-Length'])
    def seekable(s): return True
    def readable(s): return True
    def tell(s): return s.pos
    def seek(s, o, w=0):
        s.pos = o if w == 0 else s.pos + o if w == 1 else s.size + o
        return s.pos
    def read(s, n=-1):
        if n < 0 or s.pos + n > s.size: n = s.size - s.pos
        if n <= 0: return b''
        rq = urllib.request.Request(s.url, headers={'Range': 'bytes=%d-%d' % (s.pos, s.pos + n - 1)})
        d = urllib.request.urlopen(rq, timeout=120).read(); s.pos += len(d); return d
    def readinto(s, b):
        d = s.read(len(b)); b[:len(d)] = d; return len(d)
def ok(l):
    l = l.lower()
    if 'noncommercial' in l or 'non-commercial' in l or 'noderiv' in l or 'no deriv' in l: return False
    return l.startswith('attribution') or l.startswith('creative commons attribution') or 'cc0' in l or l.startswith('public domain')
rows = json.load(open(sys.argv[1])); outroot = sys.argv[2]
groups = {'folk': ['Folk'], 'pop': ['Pop'], 'soul': ['Soul-RnB', 'Jazz', 'Blues', 'Easy Listening']}
have = set(int(d.split('_')[-1]) for d in os.listdir(outroot))
old = json.load(open('meta_x/selection.json'))
rnd = random.Random(20261206)
sel = []
for g, gt in groups.items():
    c = [x for x in rows if x['set.subset'] in ('small', 'medium') and ok(x['track.license'])
         and x['track.genre_top'] in gt and x['track.bit_rate'] and int(float(x['track.bit_rate'])) >= 192000
         and float(x['track.duration'] or 0) > 60 and int(x['id']) not in have]
    rnd.shuffle(c); seen = set(y['artist.name'] for y in old if y['group'] == g); k = sum(1 for y in old if y['group'] == g)
    for x in c:
        if x['artist.name'] in seen: continue
        seen.add(x['artist.name']); x['group'] = g; sel.append(x); k += 1
        if k >= 20: break
json.dump(old + sel, open(sys.argv[3], 'w'), indent=1)
zs = {}
for sub in ('small', 'medium'):
    zs[sub] = zipfile.ZipFile(Remote(BASE + 'fma_%s.zip' % sub))
    print(sub, len(zs[sub].namelist()), flush=True)
for x in sel:
    sub = x['set.subset']; tid = int(x['id'])
    name = 'fma_%s/%03d/%06d.mp3' % (sub, tid // 1000, tid)
    dst = os.path.join(outroot, x['group'] + '_%06d' % tid)
    os.makedirs(dst, exist_ok=False)
    with zs[sub].open(name) as f, open(os.path.join(dst, 'a.mp3'), 'wb') as o: o.write(f.read())
    print(x['group'], tid, flush=True)
