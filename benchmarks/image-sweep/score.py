import csv,json,statistics as st,sys
from pathlib import Path as P
from collections import defaultdict
names=json.load(open('../lock.json' if P('../lock.json').exists() else 'pilot/lock.json'))[0]
expected=json.load(open('selection.json'))
manifest={r[0]:r for r in map(json.loads,open('fetched' if P('fetched').exists() else 'inputs.jsonl'))}
assert len(expected)==773
data=defaultdict(dict)
for p in sorted(P('.').glob('pass*.csv')):
 for r in csv.DictReader(p.open()):
  t=int(r['trial']);k=r['image'];n=r['method']
  assert r['input_sha']==manifest[k][-1] and int(r['pixels'])==manifest[k][3] and (t,k) not in data[n]
  data[n][t,k]=r
common=set.intersection(*[{i for t,i in data[n] if t==1} for n in names])
old={r[-1] for r in json.load(open('../manifest.json' if P('../manifest.json').exists() else 'pilot/manifest.json'))}
groups={'all':set(expected),'common':common,'new':{i for i in manifest if manifest[i][-1] not in old},**{g:{k for k in expected if k.startswith(g)} for g in ['pro','photo_tecnick','screenshot_game','screenshot_web']}}
print('common',len(common),'excluded',sorted(set(expected)-common)[:5])
for n in names:
 missing=set(expected)-{i for t,i in data[n] if t==1}
 if missing:print(n,len(missing),sorted(missing)[:3])
repeat={n for n in names if n.startswith('ARYM')}
with open('scores.csv','w') as out,open('timings.csv','w') as passes:
 w=csv.writer(out);p=csv.writer(passes)
 cols=['encode','decode','roundtrip']
 w.writerow(['group','method','images','passes','bytes','bpp','ratio','peak_MB']+sum(([c,c+'_min',c+'_max',c+'_dominated_by'] for c in cols),[]))
 p.writerow(['group','method','trial','bytes','bpp','ratio',*cols])
 for g,keys in groups.items():
  if not keys:continue
  results={}
  for n in names:
   trials=[]
   for t in range(1,4):
    if not all((t,k) in data[n] for k in keys):break
    rs=[data[n][t,k] for k in sorted(keys)]
    total=lambda c:sum(float(r[c]) for r in rs)
    m=total('pixels')/1e6;s=int(total('bytes'));e=total('enc');d=total('dec')
    stats=[s,8*s/(m*1e6),3*m*1e6/s,m/e,m/d,m/(e+d)]
    p.writerow([g,n,t,*stats]);trials.append(stats)
   if not trials:continue
   peak=max(int(r[c]) for (t,k),r in data[n].items() if k in keys for c in ['enc_rss','dec_rss'])/1e6
   results[n]=([st.median(v) for v in zip(*trials)],peak,trials)
  for n,(a,peak,trials) in sorted(results.items(),key=lambda kv:kv[1][0][0]):
   row=[g,n,len(keys),len(trials),*a[:3],peak];ds=[]
   for j in range(3,6):
    v=[r[j] for r in trials]
    dom=[k for k,(b,_,_) in results.items() if b[0]<=a[0] and b[j]>=a[j] and (b[0]<a[0] or b[j]>a[j])]
    row.extend([a[j],min(v),max(v),' '.join(dom)]);ds.append(dom)
   w.writerow(row)
   if g in ('all','common') and not (ds[0] and ds[2]):repeat.add(n)
   if (g in ('all','common') and not ds[0]) or n.startswith('ARYM'):print(g,n,*[round(v,3) for v in a[2:]],ds[0][:2])
if '--choose' in sys.argv:
 assert len(common)>700 and len(manifest)==773
 with open('repeat.txt','x') as f:print(*sorted(repeat),file=f)
