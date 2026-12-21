from pathlib import Path
src=Path('run.py').read_text()
exec(src[:src.index('D=Path')])
D=p.resolve()
exec(src[src.index('def exe'):src.index('bins=')])
exec(src[src.index('env=dict'):src.index('priority=')])
exec(src[src.index('import signal'):src.index("if __name__")])
jobs={}
for tag in ['f1','h0','f6','h2','f10','h4']:
 jobs[('Fast-LZMA2-' if tag[0]=='f' else 'LZHAM-')+tag[1:]]=['./extra '+a+tag+' @ #' for a in 'cd']
with open(p/'additional.csv','w',buffering=1) as f:
 w=csv.writer(f);w.writerow('method group file input bytes enc dec sha256'.split())
 for n in jobs:
  start=time.monotonic()
  for g,fs in groups.items():
   for x in fs:
    left=120-(time.monotonic()-start)
    if left<=0:raise TimeoutError
    w.writerow([n,g,os.path.relpath(x),x.stat().st_size,*test(n,x,left)])
  print(n,time.monotonic()-start,flush=True)
