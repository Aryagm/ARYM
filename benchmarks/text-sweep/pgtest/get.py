from pathlib import Path
import urllib.request as u,json,concurrent.futures as cf,time,hashlib,base64
p=Path(__file__).parent
a=json.load(u.urlopen('https://storage.googleapis.com/storage/v1/b/deepmind-gutenberg/o?prefix=test%2F&fields=items(name,size,md5Hash)'))['items']
a=[i for i in a if i['name'].endswith('.txt')];assert len(a)==100
(p/'manifest.json').write_text(json.dumps(a,indent=2))
def get(i):
 f=p/'data'/Path(i['name']).name
 for j in range(4):
  try:
   b=f.read_bytes() if f.exists() else u.urlopen('https://storage.googleapis.com/deepmind-gutenberg/'+i['name'],timeout=15).read()
   assert len(b)==int(i['size']) and base64.b64encode(hashlib.md5(b).digest()).decode()==i['md5Hash']
   f.write_bytes(b);return len(b)
  except Exception as e:
   if j==3:raise
   time.sleep(1)
with cf.ThreadPoolExecutor(8) as pool:print(sum(pool.map(get,a)))
