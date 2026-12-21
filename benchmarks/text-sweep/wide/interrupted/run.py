from pathlib import Path
import time,os,sys,json,csv,hashlib,random,tempfile,subprocess as sp,shutil
os.chdir(Path(__file__).resolve().parent.parent)
p=Path('wide')
J=lambda f:json.loads(Path(f).read_text())
sha=lambda f:hashlib.sha256(Path(f).read_bytes()).hexdigest()
base=J('pgtest/freeze.json')
groups={};bench={};filemap={}
for folder in map(Path,['texts','texts/nltk','more']):
 m=J(folder/'jobs.json')
 assert m['jobs']==base['jobs']
 for k,h in m['hashes'].items():
  assert sha(k)==h,k
  if k not in base['hashes']:filemap[str(Path(k).resolve())]=h
 for g,fs in m['groups'].items():
  if g.startswith('WMT13'):g='WMT13 combined'
  for f in fs:
   x=next(Path(k).resolve() for k in m['hashes'] if k.endswith('/'+f) or k==f)
   groups.setdefault(g,[]).append(x)
 bench.update(J(folder.parent/'scores.json' if folder.name=='nltk' else folder/'scores.json'))
assert len(groups)==15 and sum(map(len,groups.values()))==196
D=Path('../../../prose/full').resolve()
jobs={}
for name,(t,c,d) in J('../../../finaltext/main.json').items():
 if name.startswith('ARYM') or '@1' in name:continue
 n=name.split('@')[0]
 if n in base['jobs']:continue
 jobs[n]=[c,d]
for n,(c,d,a) in J('../../../finaltext/other.json').items():jobs[n]=[c,d]
for i in [7,10,12]:
 jobs['7zPPMd'+str(i)]=[x.replace('o=6:',f'o={i}:') for x in jobs['7zPPMd6']]
for i in range(3):
 for flag in ['','p']:
  jobs[f'BSC{i}{flag}-64']=[f'../../bsc/bsc {a} @ # -e{i}{flag} -b64 -T4' for a in 'ed']
for i in [6,7,8,9]:
 for b in ['1M','4M']:
  jobs[f'Kanzi{i}-{b}']=[f'../../kanzi/kanzi -c -v 0 -i @ -o # -l {i} -b {b} -j 4 -f','../../kanzi/kanzi -d -v 0 -i @ -o # -j 4 -f']
jobs['bzip3-4']=['../../bzip3/bzip3 -e -j 4 -b 4 -c','../../bzip3/bzip3 -d -j 4 -c']
jobs['bsc-m03']=['../../lean/trials/push/wide/m03-build/bsc-m03 '+a+' @ #' for a in 'ed']
for i in range(6,10):
 jobs[f'Kanzi{i}auto1']=[f'../../kanzi/kanzi -c -v 0 -i @ -o # -l {i} -b auto -j 1 -f','../../kanzi/kanzi -d -v 0 -i @ -o # -j 1 -f']
for i in [1,5,9]:
 jobs[f'7zLZMA{i}']=[f'./7zz a -t7z -m0=LZMA2 -mx={i} -mmt=4 -si a.7z','./7zz x -so a.7z']
def exe(cmd):
 k=cmd.split()[0]
 return str((D/k).resolve()) if '/' in k else shutil.which(k)
bins={exe(c) for c,d in jobs.values()}|{str(D.parent/'wrt')}
env=dict(os.environ,OMP_NUM_THREADS='4',OMP_THREAD_LIMIT='4')
priority='7zPPMd8 7zPPMd6 PPMd10 PPMd12 PPMd7 bzip3 Kanzi8auto Kanzi9auto Kanzi9 7zPPMd10 7zPPMd12 7zPPMd7 bzip3-4 Kanzi7-1M Kanzi6-1M Kanzi7-4M Kanzi6-4M brotli9 brotli10 brotli11 xz6 xz9e'.split()
order=list(dict.fromkeys(priority+sorted(jobs,key=lambda n:(n.startswith(('PAQ','cmix','ZPAQ','MCM','LPAQ','WRT+')),n))))
print(len(jobs),set(priority)-jobs.keys(),[x for x in bins if not x or not Path(x).exists()],flush=True)
(p/'plan.json').write_text(json.dumps(dict(jobs=jobs,groups={g:[os.path.relpath(x) for x in fs] for g,fs in groups.items()},bins={os.path.relpath(x):sha(x) for x in bins if x and Path(x).exists()}),indent=2))
import signal
def alarm(*args): raise TimeoutError()
signal.signal(signal.SIGALRM,alarm)
def test(n,x,limit):
 c,d=jobs[n];start=time.monotonic()
 with tempfile.TemporaryDirectory() as tmp:
  wd=Path(tmp);a,b,u=[wd/k for k in ('a','b','u')]
  def go(cmd,src,dst,cwd=wd):
   args=[exe(cmd)]+[str(src) if z=='@' else str(dst) if z=='#' else z for z in cmd.split()[1:]]
   with open(src,'rb') as inp,open(os.devnull if '#' in cmd or cmd.startswith('./7zz a') or n.startswith(('MCM','PAQ','cmix')) else dst,'wb') as out:
    t=time.monotonic()
    signal.setitimer(signal.ITIMER_REAL,max(.01,limit-(t-start)))
    try:sp.run(args,stdin=inp,stdout=out,stderr=sp.DEVNULL,env=env,cwd=cwd,check=True)
    finally:signal.setitimer(signal.ITIMER_REAL,0)
    return time.monotonic()-t
  w=n.startswith('WRT+');dic=D.parent/'paq8hp12any_src'
  if n.startswith('7z'):a=wd/'a.7z'
  other=n.startswith(('MCM','PAQ','cmix'))
  if other:
   a=wd/J('../../../finaltext/other.json')[n][2];b=wd/'book.txt';shutil.copy(x,b)
   if n=='PAQ8hp12':
    for z in dic.glob('*.dic'):shutil.copy(z,wd)
  e=(go('../wrt c @ #',x,u,dic) if w else 0)+go(c,u if w else x,a)
  if other:b.unlink()
  if w:u.unlink()
  v=go(d,a,u if w else b)+(go('../wrt d @ #',u,b,dic) if w else 0)
  assert b.read_bytes()==x.read_bytes(),n
  return a.stat().st_size,e,v,sha(a)
if __name__=='__main__':
 raw=open(p/'raw.csv','a',buffering=1);status=open(p/'status.csv','a',buffering=1)
 if not raw.tell():raw.write('method,group,file,input,bytes,enc,dec,sha256\n')
 if not status.tell():status.write('method,group,status,elapsed\n')
 done={(r['method'],r['group']) for r in csv.DictReader(open(p/'status.csv'))}
 for n in order:
  print(time.strftime('%T'),n,flush=True)
  used=0
  for g,fs in sorted(groups.items(),key=lambda k:sum(x.stat().st_size for x in k[1])):
   if (n,g) in done:continue
   if n.endswith('-64') and g!='Pizza & Chili':continue
   if n.endswith('auto1') and g!='Pizza & Chili' and n[5] in '67':continue
   start=time.monotonic();state='ok'
   limit=max(.25,4*max(v['raw']/1e6/v['speed'] for k,v in bench[g].items() if k.startswith(('Speed','Layout','Repeat')))) if n.startswith(('bsc-m03','PAQ','cmix','ZPAQ','MCM','LPAQ','WRT+','Kanzi-T')) else 120
   try:
    for x in sorted(fs,key=lambda x:-x.stat().st_size):
     left=min(limit,120-used)-(time.monotonic()-start)
     if left<=0:raise TimeoutError()
     csv.writer(raw).writerow([n,g,os.path.relpath(x),x.stat().st_size,*test(n,x,left)])
   except (sp.TimeoutExpired,TimeoutError):state='time cap'
   except Exception as ex:state=str(ex);print(n,g,state,flush=True)
   elapsed=time.monotonic()-start;used+=elapsed
   csv.writer(status).writerow([n,g,state,elapsed])
   if state not in ('ok','time cap'):break
