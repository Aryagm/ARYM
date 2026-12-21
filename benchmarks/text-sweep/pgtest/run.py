from pathlib import Path
import os,csv,json,time,random,subprocess as sp,tempfile,hashlib,base64
os.chdir(Path(__file__).resolve().parent.parent)
p=Path('pgtest')
files=[p/'data'/Path(i['name']).name for i in json.load(open(p/'manifest.json'))]
assert len(files)==100
for f,i in zip(files,json.load(open(p/'manifest.json'))):
 assert base64.b64encode(hashlib.md5(f.read_bytes()).digest()).decode()==i['md5Hash']
old=json.load(open(p/'freeze.json'))
jobs=old['jobs']
sha=lambda f:hashlib.sha256(Path(f).read_bytes()).hexdigest()
hashes={str(k):sha(k) for k in files+[j[0].split()[0] for j in jobs.values()]}
for k,v in hashes.items(): assert old['hashes'].get(k,v)==v
env=dict(os.environ,OMP_NUM_THREADS='4',OMP_THREAD_LIMIT='4')
with tempfile.TemporaryDirectory() as td,open(p/'raw.csv','x') as log:
 json.dump(dict(jobs=jobs,hashes=hashes),open(p/'jobs.json','w'),indent=2)
 w=csv.writer(log);w.writerow('pass,file,method,input,bytes,enc,dec,sha256,tag'.split(','))
 a,b=Path(td)/'a',Path(td)/'b'
 for i in range(4):
  fs=files[:] if i else files[:1];random.Random(i).shuffle(fs)
  for j,x in enumerate(fs):
   if j%10==0:print(i,j,time.time(),flush=True)
   raw=x.read_bytes();names=list(jobs);random.Random(str(i)+x.name).shuffle(names)
   for n in names:
    times=[]
    for cmd,u,v in zip(jobs[n],[x,a],[a,b]):
     args=[str(u) if z=='@' else str(v) if z=='#' else z for z in cmd.split()]
     t=time.perf_counter()
     if n.startswith('PPMd'):
      with open(u,'rb') as src,open(v,'wb') as dst:sp.run(args,check=True,stdin=src,stdout=dst,env=env)
     else:sp.run(args,check=True,env=env,stdout=sp.DEVNULL)
     times.append(time.perf_counter()-t)
    assert raw==b.read_bytes(),(x,n)
    w.writerow([i,x.name,n,len(raw),a.stat().st_size,*times,sha(a),a.read_bytes()[:4].hex()]);log.flush()
    a.unlink();b.unlink()
for k,v in hashes.items():assert sha(k)==v
