from agg import *
import subprocess
for wide in (False,True):
 name='ARYM-pareto'+('-full' if wide else '')
 s=['<svg xmlns="http://www.w3.org/2000/svg" width="2600" height="1800" viewBox="0 0 1300 900"><rect width="1300" height="900" fill="#fbfaf7"/>']
 ink='#211e2d';gray='#555360';purple='#7239c3'
 def txt(x,y,t,size=20,c=ink,b=False,a='start'):
  s.append(f'<text x="{x}" y="{y}" font-family="Arial" font-size="{size}" font-weight="{700 if b else 400}" text-anchor="{a}" fill="{c}">{t}</text>')
 def line(x,y,u,v,c='#dbd9dc',w=1,d=''):
  s.append(f'<path d="M{x} {y}L{u} {v}" fill="none" stroke="{c}" stroke-width="{w}" stroke-dasharray="{d or "none"}"/>')
 def dot(x,y,r,c,edge=1.5):
  s.append(f'<circle cx="{x}" cy="{y}" r="{r}" stroke="#fbfaf7" stroke-width="{edge}" fill="{c}"/>')
 lo,hi,mx=(1.5,4.65,105) if wide else (4,4.45,35)
 X=lambda x:107+1127*x/mx
 Y=lambda y:754-548*(y-lo)/(hi-lo)
 def xy(n):
  x,y=pts[n];return X(x),Y(y)
 txt(57,69,'Lossless text compression',46,ink,True)
 txt(57,112,'Geometric means across 15 collections  ·  71 competing settings with complete results',24,gray)
 txt(1237,66,'ARYM',32,purple,True,'end')
 txt(107,178,'Compression ratio ↑',23,ink,True)
 line(590,170,655,170,gray,3,'6 7');dot(623,170,6,gray);txt(669,177,'Competitor frontier',21,gray)
 line(938,170,1003,170,purple,4);dot(970,170,9,purple);txt(1017,177,'With ARYM',21,purple,True)
 for i in range(7 if wide else 10):
  v=lo+i*(.5 if wide else .05)
  line(107,Y(v),1234,Y(v))
  txt(92,Y(v)+7,f'{v:.2f}×',19,gray,False,'end')
 for i in range(0,101 if wide else 36,10 if wide else 5):
  line(X(i),754,X(i),761,gray)
  txt(X(i),788,str(i),20,gray,False,'middle')
 line(107,754,1234,754,gray,1.5)
 txt(670,845,'Round-trip throughput (MB/s) →',24,ink,True,'middle')
 s.append('<clipPath id="area"><rect x="105" y="202" width="1130" height="552"/></clipPath><g clip-path="url(#area)">')
 def path(ns):return ' '.join('%f,%f'%xy(n) for n in ns)
 f=front(base);new=front(pts)
 def segment(q):return q[q.index('Kanzi8'):q.index('Kanzi6')+1]
 assert segment(new)==['Kanzi8','Layout2','Layout1','Kanzi6']
 s.append(f'<polygon points="{path(segment(new)+segment(f)[::-1])}" fill="#d7bafa"/>')
 for n in base:
  if n not in f:dot(*xy(n),5.5,'#b5b2bf')
 s.append(f'<polyline points="{path(f)}" stroke="{gray}" stroke-width="3" stroke-dasharray="6 7" fill="none"/>')
 s.append(f'<polyline points="{path(segment(new))}" stroke="{purple}" stroke-width="4.5" stroke-linejoin="round" fill="none"/>')
 for n in f:dot(*xy(n),6,gray)
 for n in ('Layout1','Layout2'):dot(*xy(n),11,purple,2.5)
 s.append('</g>')
 def lab(n,t,dx,dy,a='middle',sz=19):
  x,y=xy(n);txt(x+dx,y+dy,t,sz,gray,False,a)
 if not wide:
  lab('Kanzi9','Kanzi 9',0,-19);lab('Kanzi8','Kanzi 8',24,-14,'start')
  lab('PPMd12','PPMd 12',-16,-7,'end');lab('Kanzi7','Kanzi 7',-16,32,'end')
  lab('Kanzi7-4M','Kanzi 7 (4 MiB)',-14,24,'end')
  lab('Kanzi6','Kanzi 6',-8,35,'end');lab('BSC2','BSC 2',0,-21)
  lab('BSC1','BSC 1',0,-21);lab('BSC0','BSC 0',25,-33)
  lab('7zPPMd6','7-Zip PPMd 6',10,32);lab('bzip3','bzip3',-12,30,'end')
  for n,tag,dx,dy in [('Layout2','Adaptive',-38,-72),('Layout1','Static',54,-60)]:
   x,y=xy(n);u=x+dx;v=y+dy
   line(x,y,u,v+36,purple,1.8);dot(x,y,11,purple,2.5)
   txt(u,v,'ARYM '+tag,24,purple,True,'middle')
   txt(u,v+26,'%.3f×  ·  %.2f MB/s'%(pts[n][1],pts[n][0]),19,purple,False,'middle')
 else:
  lab('Kanzi9','Kanzi 9',0,-18,'start');lab('Kanzi8auto','Kanzi 8 auto',12,7,'start')
  lab('BSC1','BSC 1',4,-14);lab('BSC0','BSC 0',12,-8,'start');lab('Kanzi6auto','Kanzi 6 auto',14,0,'start');lab('Kanzi4','Kanzi 4',14,0,'start')
  lab('Kanzi3','Kanzi 3',10,-12,'start');lab('Kanzi2','Kanzi 2',10,-10,'start');lab('zstd1','Zstd 1',10,-10,'start');lab('zstd4','Zstd 4',12,-14,'start');lab('lz41','LZ4',0,-16,'start')
  lab('brotli10','Brotli 10',-6,-15,'start');lab('gzip6','gzip 6',-12,20,'end')
  lab('lz49','LZ4 HC',0,30)
  txt(297,226,'ARYM',26,purple,True,'middle')
 s.append('</svg>')
 subprocess.run(['rsvg-convert','-o',str(p/(name+'.png'))],input=''.join(s).encode(),check=True)
with open(p/'aggregate.csv','w') as out:
 w=csv.writer(out);w.writerow(['method','MBps','ratio','competitor_frontier','with_ARYM'])
 for n,(v,r) in sorted(pts.items(),key=lambda kv:kv[1]):w.writerow([n,v,r,n in f,n in new])
