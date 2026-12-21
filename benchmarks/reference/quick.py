from pathlib import Path
import sys,os,subprocess as sp,tempfile,csv,time,json,hashlib,random,datetime
P=Path(__file__).resolve().parent
R=P.parent
sys.path.insert(0,str(R/'sprint'))
from check import files,validate
validate()
D=P/'data'
groups={'Original23':files,'Shakespeare':files[:1],'Calgary':files[5:],
 'Canterbury':sorted(p for p in (D/'canterbury').glob('*') if p.name!='SHA1SUM'),
 'Bible':[D/'large/bible.txt'],'TwitterJSON':[D/'twitter.json'],'enwik8':[D/'enwik8']}
assert len(groups['Canterbury'])==11 and len(groups['Calgary'])==18
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
manifest={str(p.relative_to(R)):dict(size=p.stat().st_size,sha=sha(p),groups=[g for g,v in groups.items() if p in v]) for p in dict.fromkeys(sum(groups.values(),[]))}
def freeze(name,obj):
 p=P/name
 if p.exists():assert json.loads(p.read_text())==obj
 else:p.write_text(json.dumps(obj,indent=2))
freeze('manifest.json',manifest)
cmds={'Dense':['refine dense','refine d'],'Shared':['refine shared','refine d'],'Turbo':['refine turbo','refine d'],
'Zstd3':['zstd -q --single-thread -3 -c','zstd -qd -c'],'Zstd19':['zstd -q --single-thread -19 -c','zstd -qd -c'],
'Zstd3-T4':['zstd -q -T4 -3 -c','zstd -qd -c'],'LZ4':['lz4 -q -T1 -1 -c','lz4 -q -d -c'],
'gzip9':['gzip -n -9 -c','gzip -d -c'],'bzip2-9':['bzip2 -9 -c','bzip2 -d -c'],'XZ6':['xz -T1 -6 -c','xz -T1 -dc'],
'Brotli11':['brotli -q 11 -c','brotli -d -c'],'PPMd6':['ppm c','ppm d'],'ZPAQ5':['zstream c','zstream d']}
freeze('commands.json',cmds)
def execute(cmd,src,dst):
 args=cmd.split()
 if args[0] in ('refine','ppm','zstream'): args[0]=str(P/'bin'/args[0])
 direct=cmd.startswith(('refine','zstream'))
 t=time.perf_counter_ns()
 with open(src,'rb') as f,open(os.devnull if direct else dst,'wb') as out:
  with sp.Popen(args+([src,dst] if direct else []),stdin=f,stdout=out) as proc:
   _,status,u=os.wait4(proc.pid,0)
   proc.returncode=os.waitstatus_to_exitcode(status)
   if proc.returncode:raise RuntimeError((args,src,proc.returncode))
 return [(time.perf_counter_ns()-t)/1e9,u.ru_maxrss,u.ru_utime+u.ru_stime]
def run():
 path=P/'raw.csv'
 done=set()
 if path.exists():
  with path.open() as f:done={(r['codec'],r['file'],int(r['round'])) for r in csv.DictReader(f)}
 with tempfile.TemporaryDirectory() as temp,path.open('a',buffering=1) as f:
  w=csv.writer(f)
  if not path.stat().st_size:w.writerow('codec file round input archive enc_s enc_rss enc_cpu dec_s dec_rss dec_cpu archive_sha256 verified utc load1'.split())
  a=Path(temp)/'a';b=Path(temp)/'b'
  for trial in range(3):
   order=list(cmds)
   random.Random(110+trial).shuffle(order)
   for key in order:
    if sys.argv[1:] and key not in sys.argv[1:]:continue
    if trial and key not in ('Dense','Shared','Turbo','Zstd3','Zstd3-T4','LZ4','PPMd6','gzip9'):continue
    for name,m in manifest.items():
     if (key,name,trial) in done:continue
     src=R/name
     c=execute(cmds[key][0],src,a)
     d=execute(cmds[key][1],a,b)
     if sha(b)!=m['sha']:raise ValueError((name,key))
     w.writerow([key,name,trial,m['size'],a.stat().st_size,*c,*d,sha(a),1,datetime.datetime.now(datetime.timezone.utc).isoformat(),os.getloadavg()[0]])
     a.unlink();b.unlink()
    print(trial,key,time.strftime('%H:%M:%S'),flush=True)
if __name__=='__main__':run()
