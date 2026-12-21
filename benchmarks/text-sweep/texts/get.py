import urllib.request as u,zipfile,io,hashlib,json
from pathlib import Path
p=Path(__file__).parent/'nltk'
meta={}
for n in ['gutenberg','inaugural','state_union','webtext']:
 url='https://raw.githubusercontent.com/nltk/nltk_data/gh-pages/packages/corpora/'+n+'.zip'
 data=u.urlopen(url,timeout=30).read()
 z=zipfile.ZipFile(io.BytesIO(data))
 names=[k for k in z.namelist() if k.endswith('.txt') and k.startswith(n+'/')]
 print(n,len(names),sum(z.getinfo(x).file_size for x in names),[x for x in z.namelist() if x not in names][:8],flush=True)
 for x in names:
  assert len(Path(x).parts)==2
  (p/n).mkdir(exist_ok=True)
  (p/x).write_bytes(z.read(x))
 meta[n]=dict(url=url,sha256=hashlib.sha256(data).hexdigest(),files=names)
 (p/'sources.json').write_text(json.dumps(meta,indent=2))
