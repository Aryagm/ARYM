from pathlib import Path
import pyarrow.parquet as pq,zipfile,tarfile,re,html,json,hashlib
p=Path(__file__).resolve().parent
groups={}
def put(g,f,b):
 (p/'data'/f).write_bytes(b)
 groups.setdefault(g,[]).append('data/'+f)
 print(g,f,len(b))
for split in ['test','validation','train']:
 rows=pq.read_table(p/(split+'.parquet'))['text'].to_pylist()
 put('WikiText-2 Raw',split+'.txt',''.join(rows).encode())
with tarfile.open(p/'wmt.tgz') as t:
 for n in sorted(t.getnames()):
  lines=re.findall(r'<seg [^>]*>(.*?)</seg>',t.extractfile(n).read().decode(),re.S)
  assert len(lines)==3000,len(lines)
  lang=n.split('.')[-2]
  put('WMT13 '+lang,lang+'.txt',('\n'.join(map(html.unescape,lines))+'\n').encode())
with zipfile.ZipFile(p/'brown.zip') as z:
 fs=sorted(n for n in z.namelist() if re.fullmatch('brown/c[a-z][0-9]+',n))
 assert len(fs)==500
 for genre in sorted(set(n[7] for n in fs)):
  put('Brown','brown-'+genre,b'\n'.join(re.sub(rb'/(?:[^/\s]+)(?=\s|$)',b'',z.read(n)) for n in fs if n[7]==genre))
with zipfile.ZipFile(p/'reuters.zip') as z:
 fs=sorted(n for n in z.namelist() if n.split('/')[-1].isdigit())
 assert len(fs)==10788
 for s in ['training','test']:
  put('Reuters','reuters-'+s,b'\n'.join(z.read(n) for n in fs if '/'+s+'/' in n))
with tarfile.open(p/'movie.tgz') as t:
 for s in ['pos','neg']:
  fs=sorted(n for n in t.getnames() if '/'+s+'/' in n and n.endswith('.txt'))
  assert len(fs)==1000
  put('Cornell','movie-'+s,b'\n'.join(t.extractfile(n).read() for n in fs))
put('Pizza & Chili','english.50MB',__import__('gzip').decompress((p/'pizza.gz').read_bytes()))
(p/'groups.json').write_text(json.dumps(groups,indent=2))
