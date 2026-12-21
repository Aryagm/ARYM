from analyze import *
from collections import Counter
import hashlib
status=load('status.csv')
assert len(status)==len(set((x['method'],x['group']) for x in status))
for f,h in plan['bins'].items():assert hashlib.sha256((p.parent/f).read_bytes()).hexdigest()==h
for folder in ['texts','texts/nltk','more']:
 m=J('../'+folder+'/jobs.json')
 for f,h in m['hashes'].items():assert hashlib.sha256((p.parent/f).read_bytes()).hexdigest()==h
for g,n in complete:assert score(g,n,0)
for g,ns in J('recheck.json').items():
 for n in ns:
  reps=[score(g,n,i) for i in (1,2,3)]
  assert all(reps) and len({s[0] for s in reps})==1
  if n in old[g]:assert reps[0][0]==old[g][n]['archive']
  else:assert reps[0][0]==score(g,n,0)[0]
print('screen',Counter(r['status'] for r in status),'verified',len(load('raw.csv')),'recheck',len(load('confirm.csv')))
print('methods completed at least once',len({n for g,n in complete}),'no complete group',sorted(plan['jobs'].keys()-{n for g,n in complete}))
print('single',sum(not x[4] for x in result),'any',sum(bool(x[5]) for x in result))
for g in plan['groups']:
 hits=[]
 for i in (1,2,3):
  d={n:score(g,n,i) for n in J('recheck.json')[g]}
  hits.append(dom(d,'Layout2'))
 print(g,hits)
