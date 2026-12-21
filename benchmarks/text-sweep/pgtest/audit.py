import csv,json,statistics,collections,hashlib
from pathlib import Path
p=Path(__file__).resolve().parent
def read(name):
 with (p/name).open() as f:return list(csv.DictReader(f))
m=json.loads((p/'freeze.json').read_text())
j=json.loads((p/'jobs.json').read_text())
assert m['jobs']==j['jobs'] and all(j['hashes'][k]==v for k,v in m['hashes'].items())
rows=read('raw.csv');data=read('books.csv')
assert len(data)==100 and len(rows)==6923
byfile={r['file']:r for r in data}
assert sum(int(r['input']) for r in data)==41289101
seen={}
for r in rows:
 key=(r['file'],r['method'])
 assert seen.setdefault(key,r['sha256'])==r['sha256']
 assert r['input']==byfile[key[0]]['input'] and r['bytes']==byfile[key[0]][key[1]]
assert len(seen)==2300
s={r['method']:r for r in read('summary.csv') if r['group']=='all'}
rivals=[n for n in s if not n.startswith(('Speed','Layout','Repeat'))]
print('Original books, methods, verified rows:',len(data),len(s),len(rows))
for n in m['primary']:
 print(n,collections.Counter(r['tag'][:4] for r in rows if r['pass']=='1' and r['method']==n))
 print('Smaller than every non-ARYM baseline:',sum(int(b[n])<min(int(b[x]) for x in rivals) for b in data))
 for other in ['Kanzi8','Kanzi7','Speed'+n[-1]]:
  gaps=[int(b[other])-int(b[n]) for b in data]
  print(other,'win/tie/loss',sum(g>0 for g in gaps),gaps.count(0),sum(g<0 for g in gaps),'saved bytes',sum(gaps),'aggregate %',round(100*sum(gaps)/int(s[other]['archive']),3),'speed factor',round(float(s[n]['speed'])/float(s[other]['speed']),3),'leave-one-out bytes saved range',sum(gaps)-max(gaps),sum(gaps)-min(gaps))
 for i in (1,2,3):
  rr=[r for r in rows if int(r['pass'])==i]
  speed={name:41.289101/sum(float(r['enc'])+float(r['dec']) for r in rr if r['method']==name) for name in s}
  print('pass',i,round(speed[n],3),'dominators',[x for x in s if x!=n and speed[x]>=speed[n] and int(s[x]['archive'])<=int(s[n]['archive'])])
