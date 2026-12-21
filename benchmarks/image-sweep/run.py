import csv,hashlib,os,json,subprocess as sp,time,random,shlex,tempfile,shutil
from pathlib import Path as P
os.chdir(P(__file__).resolve().parent.parent.parent)
os.environ.update(OMP_NUM_THREADS='3',OMP_THREAD_LIMIT='3',MAGICK_THREAD_LIMIT='1')
for k in ['AUTO_FORCE','AUTO_VERBOSE']:os.environ.pop(k,None)
sha=lambda x:hashlib.sha256(x.read_bytes()).hexdigest()
jobs,digests=json.load(open('rc1/lock.json'))
def verify():
 for c,d in digests.items():assert sha(P(shutil.which(c)))==d,c
verify()
def call(cmd,x,y):
 args=shlex.split(cmd.replace('@',str(x)).replace('#',str(y)))
 start=time.perf_counter()
 with sp.Popen(args,stdout=sp.DEVNULL,stderr=err) as p:
  _,s,r=os.wait4(p.pid,0); t=time.perf_counter()-start
  p.returncode=os.waitstatus_to_exitcode(s)
  if p.returncode:raise RuntimeError((args,p.returncode))
 return t,r.ru_maxrss

import sys
root=P('rc1/full')
trial=int(sys.argv[1])
names=sys.argv[2:] or list(jobs)
expected=json.loads((root/'selection.json').read_text())
assert len(expected)==773
raw=root/f'pass{trial}.csv'
done=set()
if raw.exists():
 for r in csv.DictReader(raw.open()):done.add((r['image'],r['method']))
rng=random.Random(20261220+trial)
with tempfile.TemporaryDirectory() as tmp,raw.open('a',buffering=1) as out,(root/'stderr.log').open('ab') as err,(root/'errors.log').open('a',buffering=1) as errors:
 w=csv.writer(out)
 if not raw.stat().st_size:w.writerow('trial method image pixels bytes enc dec enc_rss dec_rss input_sha archive_sha'.split())
 for group in ['pro','photo_tecnick','screenshot_game','screenshot_web']:
  ids=[k for k in expected if k.startswith(group)]
  rng.shuffle(ids)
  for i,k in enumerate(ids):
   while True:
    rows={r[0]:r for r in map(json.loads,(root/'fetched').read_text().splitlines())}
    if k in rows:break
    if (root/'fetch.failed').exists():raise RuntimeError('missing '+k)
    time.sleep(2)
   _,src,_,px,_,h=rows[k];assert src==expected[k]
   x=root/'data'/(k+'.ppm');assert sha(x)==h
   ns=names.copy();rng.shuffle(ns)
   for n in ns:
    if (k,n) in done:continue
    a=P(tmp)/'a.bin';b=P(tmp)/'b.ppm'
    try:
     e,re=call(jobs[n][0],x,a);d,rd=call(jobs[n][1],a,b)
     if sha(b)!=h:raise ValueError('mismatch')
     w.writerow([trial,n,k,px,a.stat().st_size,e,d,re,rd,h,sha(a)])
    except Exception as ex:print(trial,n,k,ex,file=errors)
    finally:a.unlink(missing_ok=True);b.unlink(missing_ok=True)
   if (i+1)%20==0 or i+1==len(ids):print(time.ctime(),trial,group,i+1,len(ids),flush=True)
verify()
