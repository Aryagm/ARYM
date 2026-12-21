import csv,json,collections,statistics,shutil
from pathlib import Path
from agg import data,point,front,pts
p=Path('extended')
groups=json.load(open('plan.json'))['groups']
runs=collections.defaultdict(lambda:collections.defaultdict(list))
for r in csv.DictReader(open('additional.csv')):runs[r['method']][r['group']].append(r)
rows=list(csv.DictReader(open('scores.csv')))
for n,gs in runs.items():
 if sum(map(len,gs.values()))!=196:continue
 data[n]=[]
 for g,files in groups.items():
  rs=gs[g];assert sorted(x['file'] for x in rs)==sorted(files)
  raw=sum(int(x['input']) for x in rs);size=sum(int(x['bytes']) for x in rs)
  speed=raw/1e6/sum(float(x['enc'])+float(x['dec']) for x in rs)
  r=dict(group=g,method=n,bytes=size,ratio=raw/size,speed=speed,passes=1,external_dominators='')
  rows.append(r);data[n].append(r)
 pts[n]=point(data[n]);print(n,pts[n])
for g in groups:
 a=[x for x in rows if x['group']==g]
 for x in a:
  x['external_dominators']=' '.join(y['method'] for y in a if not y['method'].startswith(('Layout','Speed','Repeat')) and int(y['bytes'])<=int(x['bytes']) and float(y['speed'])>=float(x['speed']) and (int(y['bytes'])<int(x['bytes']) or float(y['speed'])>float(x['speed'])))
for k in ['Layout1','Layout2']:print(k,k in front(pts),[x['group'] for x in data[k] if x['external_dominators']])
if len(pts)==73:
 with open(p/'scores.csv','w') as f:
  w=csv.DictWriter(f,fieldnames=rows[0]);w.writeheader();w.writerows(rows)
 shutil.copy('agg.py',p)
 (p/'pareto.py').write_text(Path('pareto.py').read_text().replace('65 competing','71 competing'))
