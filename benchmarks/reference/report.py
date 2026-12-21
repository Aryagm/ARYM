from pathlib import Path
import json, csv, statistics,collections,sys
P=Path(__file__).resolve().parent
m=json.loads((P/'manifest.json').read_text())
cmd=json.loads((P/'commands.json').read_text())
groups=collections.defaultdict(list)
for name,row in m.items():
 for g in row['groups']:groups[g].append(name)
groups['Canterbury9']=[f for f in groups['Canterbury'] if m[f]['sha'] not in {m[x]['sha'] for x in groups['Original23']}]
rows={}
for r in csv.DictReader((P/'raw.csv').open()):
 k=r['codec'],r['file'],int(r['round'])
 assert r['verified']=='1' and k not in rows
 rows[k]=r
def write(file,data):
 if data:
  with (P/file).open('w') as f:
   w=csv.DictWriter(f,fieldnames=list(data[0]))
   w.writeheader();w.writerows(data)
def agg(g,files,key):
 trials=[]
 for t in range(3):
  if not all((key,f,t) in rows for f in files):continue
  rr=[rows[key,f,t] for f in files]
  a=dict(round=t,group=g,codec=key)
  for col in ['input','archive','enc_s','dec_s','enc_cpu','dec_cpu','enc_rss','dec_rss']:
   a[col]=(max if col.endswith('rss') else sum)((float if col.endswith(('cpu','_s')) else int)(r[col]) for r in rr)
  trials.append(a)
 if not trials:return None,[]
 n=trials[0]['input'];b=trials[0]['archive']
 assert all(t['archive']==b for t in trials)
 s=dict(group=g,codec=key,files=len(files),trials=len(trials),input_bytes=n,archive_bytes=b,percent=100*b/n,bits_per_byte=8*b/n,ratio=n/b)
 for op in ['enc','dec']:
  times=[r[op+'_s'] for r in trials]
  med=statistics.median(times)
  s.update({op+'_s':med,op+'_MBps':n/(1e6*med),op+'_min_s':min(times),op+'_max_s':max(times),op+'_cpu_s':statistics.median(r[op+'_cpu'] for r in trials),op+'_peak_RSS':max(r[op+'_rss'] for r in trials)})
 s['peak_MB']=max(s['enc_peak_RSS'],s['dec_peak_RSS'])/1e6
 return s,trials
summary=[];alltrials=[];perfile=[]
for g,files in groups.items():
 results=[]
 for key in cmd:
  s,trials=agg(g,files,key)
  if s:results.append(s);alltrials.extend(trials)
 for r in results:
  for op in ('enc','dec'):
   a='archive_bytes';t=op+'_s'
   r[op+'_frontier']=not any(q[a]<=r[a] and q[t]<=r[t] and (q[a]<r[a] or q[t]<r[t]) for q in results)
 summary.extend(results)
for f in m:
 for key in cmd:
  s,_=agg(f,[f],key)
  if s:perfile.append(s)
write('summary.csv',summary);write('rounds.csv',alltrials);write('per-file.csv',perfile)
(P/'results.json').write_text(json.dumps(summary,indent=1))
print(len(rows),'checked pairs of',(len(cmd)+16)*len(m))

if '--final' in sys.argv:
 assert len(rows)==(len(cmd)+16)*len(m)
 for key in cmd:
  for f in m:
   hashes={rows[key,f,t]['archive_sha256'] for t in range(3) if (key,f,t) in rows}
   assert len(hashes)==1
   expected=3 if key in ('Dense','Shared','Turbo','Zstd3','Zstd3-T4','LZ4','PPMd6','gzip9') else 1
   assert all((key,f,t) in rows for t in range(expected))
