import re,zipfile,subprocess as sp,hashlib,json,io,concurrent.futures,urllib.parse
from pathlib import Path as P
from PIL import Image
sha=lambda b:hashlib.sha256(b).hexdigest()
z=zipfile.ZipFile('pro.zip')
groups={'pro':sorted(x for x in z.namelist() if x.lower().endswith('.png') and not x.startswith('__'))}
for g in ['photo_tecnick','screenshot_game','screenshot_web']:
 groups[g]=sorted(x for x,w,h in re.findall('href="(images/'+g+'/[^"]+)".*?</a> (\\d+)x(\\d+)',P('qoi.html').read_text()))
print({k:len(v) for k,v in groups.items()})
files={g+str(i):x for g,fs in groups.items() for i,x in enumerate(fs)}
assert len(files)==len(set(files.values()))==773
P('full/selection.json').write_text(json.dumps(files,indent=2))
def fetch(k):
 x=files[k]
 b=z.read(x) if k.startswith('pro') else sp.check_output(['curl','-fsSL','--retry','2','--max-time','45','https://qoiformat.org/benchmark/'+urllib.parse.quote(x)])
 try:
  im=Image.open(io.BytesIO(b)); a=im.convert('RGB');w,h=a.size
 except Image.UnidentifiedImageError:
  print('secondary PNG reader',x)
  im=Image.open(io.BytesIO(sp.check_output(['magick','png:-','-strip','png:-'],input=b)));a=im.convert('RGB');w,h=a.size
 out=f'P6\n{w} {h}\n255\n'.encode()+a.tobytes()
 P('full/data/'+k+'.ppm').write_bytes(out)
 return [k,x,im.mode,w*h,sha(b),sha(out)]
def retry(k):
 for i in range(3):
  try:return fetch(k)
  except Exception as e: print(e,flush=True)
 raise ValueError(k)
rows=[json.loads(r) for r in P('full/fetched').read_text().splitlines()] if P('full/fetched').exists() else []
assert [r[0] for r in rows]==list(files)[:len(rows)]
with concurrent.futures.ThreadPoolExecutor(10) as pool,open('full/fetched','a') as log:
 for r in pool.map(retry,list(files)[len(rows):]):
  print(json.dumps(r),file=log,flush=True); rows.append(r)
P('full/manifest.json').write_text(json.dumps(rows,indent=2))
print(sum(r[3] for r in rows))
