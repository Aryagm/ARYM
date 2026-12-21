from analyze import review,old,plan,rows,allpoints
from run import *
for k,h in plan['bins'].items():assert sha(k)==h,k
for k,v in base['jobs'].items():
 jobs[k]=[str(Path(x.split()[0]).resolve())+' '+' '.join(x.split()[1:]) for x in v]
for g in review:
 candidates=[(n,a,v) for group,n,a,r,v,k,d in allpoints if group==g and not n.startswith(('Speed','Layout','Repeat'))]
 target=old[g]['Layout2']
 closest=min((t for t in candidates if t[2]>=target['speed']),key=lambda t:t[1])
 for n in [closest[0]]:
  if n not in review[g]:review[g].append(n)
 for n in ('Speed2','Layout1','Repeat2','Speed1','Repeat1'):
  if n not in review[g] and (not old[g][n]['dominators'] or g=='Brown'):review[g].append(n)
(p/'recheck.json').write_text(json.dumps(review,indent=2))
with open(p/'confirm.csv','x',buffering=1) as out:
 w=csv.writer(out);w.writerow('method,group,file,input,bytes,enc,dec,sha256,pass'.split(','))
 for i in range(1,4):
  for g,names in review.items():
   print(time.strftime('%T'),g,i,names,flush=True)
   for x in groups[g]:
    ns=names[:];random.Random(str(x.name)+str(i)).shuffle(ns)
    for n in ns:
     w.writerow([n,g,os.path.relpath(x),x.stat().st_size,*test(n,x,120),i])
