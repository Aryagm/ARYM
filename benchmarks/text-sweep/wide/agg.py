import csv,statistics as st
from pathlib import Path
p=Path(__file__).parent
data={}
for r in csv.DictReader(open(p/'scores.csv')):
 data.setdefault(r['method'],[]).append(r)
def point(rs):
 return tuple(st.geometric_mean(float(x[k]) for x in rs) for k in ('speed','ratio'))
pts={n:point(rs) for n,rs in data.items() if len(rs)==15 and not n.startswith(('Speed','Repeat'))}
def front(d):
 best=0
 out=[]
 for n in sorted(d,key=lambda n:d[n],reverse=True):
  if d[n][1]>best:
   best=d[n][1];out.append(n)
 return out[::-1]
base={n:v for n,v in pts.items() if not n.startswith('Layout')}
if __name__=='__main__':
 print(len(base),front(base),front(pts))
 for n in sorted(pts,key=pts.get):print(n,*[round(x,4) for x in pts[n]])
