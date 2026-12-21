import json,csv,statistics as st
from pathlib import Path
from collections import defaultdict
p=Path(__file__).resolve().parent
J=lambda f:json.loads((p/f).read_text())
old={**J('../texts/scores.json'),**J('../more/scores.json')}
plan=J('plan.json')
ours=lambda n:n.startswith(('Speed','Repeat','Layout'))
def load(f):
 return list(csv.DictReader(open(p/f))) if (p/f).exists() else []
rows=defaultdict(list)
for r in load('raw.csv')+load('confirm.csv'):
 rows[r['group'],r['method'],int(r.get('pass',0))].append(r)
complete={(r['group'],r['method']) for r in load('status.csv') if r['status']=='ok'}
def score(g,n,i):
 rs=rows[g,n,i]
 if sorted(x['file'] for x in rs)!=sorted(plan['groups'][g]):return None
 size=sum(int(x['bytes']) for x in rs)
 speed=sum(int(x['input']) for x in rs)/1e6/sum(float(x['enc'])+float(x['dec']) for x in rs)
 return size,speed
def dom(d,n):
 a,t=d[n][:2]
 return [q for q,(b,v,*_) in d.items() if not ours(q) and b<=a and v>=t and (b<a or v>t)]
result=[];review={};allpoints=[]
for g,fs in plan['groups'].items():
 d={k:(r['archive'],r['speed'],3) for k,r in old[g].items()}
 for n in list(d)+list(plan['jobs']):
  if n not in d and (g,n) not in complete:continue
  rr=[score(g,n,i) for i in range(4)]
  if all(rr[1:]):rr=rr[1:]
  elif rr[0]:rr=rr[:1]
  else:continue
  assert len(set(r[0] for r in rr))==1
  d[n]=(rr[0][0],st.median(r[1] for r in rr),len(rr))
 raw=old[g]['Layout2']['raw']
 tocheck=[q for q,(a,v,_) in d.items() if not ours(q) and any(a<=d[n][0] and v>=.75*d[n][1] for n in d if ours(n) and not old[g][n]['dominators'] or n=='Layout2')]
 review[g]=['Layout2']+tocheck
 ok=[n for n in d if ours(n) and not dom(d,n)]
 dd=dom(d,'Layout2')
 front=[q for q,(b,v,_) in d.items() if not ours(q) and not dom(d,q)]
 result.append([g,len(d)-6,round(raw/d['Layout2'][0],3),round(d['Layout2'][1],2),' '.join(dd),' '.join(ok)])
 for n,(a,t,k) in d.items():
  allpoints.append([g,n,a,raw/a,t,k,' '.join(dom(d,n))])
if __name__=='__main__':
 for x in result:print(x[0],x[1],x[4] or 'pass',x[5] or 'NONE')
 for f,h,data in [('scores','group,method,bytes,ratio,speed,passes,external_dominators',allpoints),('summary','group,external_count,adaptive_ratio,adaptive_speed,adaptive_dominators,competitive_ARYM_settings',result)]:
  with open(p/(f+'.csv'),'w') as out:
   w=csv.writer(out);w.writerow(h.split(','));w.writerows(data)
 print('rechecks',sum(map(len,review.values())))
