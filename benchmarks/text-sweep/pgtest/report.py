from pathlib import Path
import csv,statistics as st,json,sys
p=Path(__file__).resolve().parent
rows=list(csv.DictReader(open(p/'raw.csv')))
jobs=json.load(open(p/'jobs.json'))['jobs']
files={Path(i['name']).name:int(i['size']) for i in json.load(open(p/'manifest.json'))}
N=int(sys.argv[1]) if len(sys.argv)>1 else 3
d={(int(r['pass']),r['file'],r['method']):r for r in rows}
assert len(d)==len(rows)
if N==3:assert len(rows)==len(jobs)*301
def size(n,f):return int(d[1,f,n]['bytes'])
out=[]
for group,fs in [('all',list(files)),('small',[f for f in files if files[f]<393216]),('large',[f for f in files if files[f]>=393216])]:
 raw=sum(files[f] for f in fs);groupdata=[]
 for n in jobs:
  for f in fs:
   assert len({d[i,f,n]['sha256'] for i in range(1,N+1)})==1
  def rate(*ks):return [raw/1e6/sum(float(d[i,f,n][k]) for f in fs for k in ks) for i in range(1,N+1)]
  t=rate('enc','dec');s=sum(size(n,f) for f in fs)
  groupdata.append(dict(group=group,n=len(fs),method=n,archive=s,ratio=raw/s,speed=st.median(t),enc=st.median(rate('enc')),dec=st.median(rate('dec')),low=min(t),high=max(t),bwt=sum(d[1,f,n]['tag'].startswith('5054') for f in fs) if n.startswith(('Speed','Layout','Repeat')) else ''))
 for r in sorted(groupdata,key=lambda r:-r['speed']):
  r['dominators']=' '.join(q['method'] for q in groupdata if q['speed']>=r['speed'] and q['archive']<=r['archive'] and (q['speed']>r['speed'] or q['archive']<r['archive']))
  out.append(r)
  if group=='all' or not r['dominators']:print(group,r['method'],r['archive'],*[round(r[k],3) for k in ['ratio','speed','low','high']],r['bwt'],r['dominators'][:25] or '*')
if N==3:
 with open(p/'summary.csv','w') as f:
  w=csv.DictWriter(f,fieldnames=out[0]);w.writeheader();w.writerows(out)
 with open(p/'books.csv','w') as f:
  w=csv.writer(f);w.writerow(['file','input']+list(jobs))
  for x in sorted(files,key=files.get):w.writerow([x,files[x]]+[size(n,x) for n in jobs])
