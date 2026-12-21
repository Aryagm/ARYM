from pathlib import Path
import csv,json
p=Path(__file__).parent
d=[r for r in csv.DictReader(open(p/'summary.csv')) if r['group']=='all']
(p/'frontier.html').write_text('''<!doctype html><meta charset="utf-8"><style>body{font:14px system-ui;color:var(--foreground,#222);margin:0}svg{display:block;width:100%}text{font:13px system-ui;fill:currentColor}circle{cursor:pointer}circle:hover{stroke:currentColor;stroke-width:2}</style>
<b>PG-19 test · 100 books</b>
<svg viewBox="0 0 710 375" id="plot"></svg><div id="info"></div>
<script>const rows='''+json.dumps(d)+'''
let x=r=>48+625*r.speed/Math.max(41,...rows.map(r=>Number(r.speed)+3)),y=r=>326-177*(r.ratio-2.8),purple='var(--chart-4,#883aba)',ours=r=>/^(Layout|Speed|Repeat)/.test(r.method)
let h='<text x="1" y="18">Compression ratio ↑</text>'
for(let k=3;k<=4.21;k+=.2)h+='<text x="2" y="'+(y({ratio:k})+4)+'">'+k.toFixed(1)+'×</text><path d="M43 '+y({ratio:k})+'h648" stroke="currentColor" opacity=".15"/>'
for(let k=0;k<=40;k+=5)h+='<text x="'+x({speed:k})+'" y="345" text-anchor="middle">'+k+'</text>'
h+='<text x="356" y="371" text-anchor="middle">Round-trip MB/s →</text>'
for(let base of [true,false]){
let best=0,pts=[]
for(let r of rows)if((!base||!ours(r))&&+r.ratio>best){best=+r.ratio;pts.push(x(r)+','+y(r))}
h+='<polyline fill="none" points="'+pts.join(' ')+'" stroke="'+(base?'currentColor':purple)+'" stroke-width="2" stroke-dasharray="'+(base?'4 4':'none')+'"/>'}
let labels={Layout2:['ARYM Layout Adaptive',-10,-12,'end'],Layout1:['ARYM Layout Static',14,-7,'start'],Kanzi8:['Kanzi 8',0,22,'middle'],Kanzi7:['Kanzi 7',4,21,'middle'],Kanzi6:['Kanzi 6',20,-10,'start'],Kanzi6auto:['Kanzi 6 auto',-5,22,'middle'],Kanzi7auto:['Kanzi 7 auto',-8,23,'end'],Zstd9:['Zstd 9',0,-12,'middle'],BSC1p:['BSC 1p',14,4,'start']}
for(let r of rows){
let c=ours(r)?purple:'currentColor',n=r.method
h+='<circle id="'+n+'" cx="'+x(r)+'" cy="'+y(r)+'" r="'+(ours(r)?5:3.7)+'" fill="'+c+'" opacity="'+(r.dominators?.52:1)+'"/>'
if(labels[n]){let [label,a,b,anchor]=labels[n];h+='<text x="'+(x(r)+a)+'" y="'+(y(r)+b)+'" text-anchor="'+anchor+'" style="color:'+c+';font-weight:600">'+label+'</text>'}}
document.getElementById('plot').innerHTML=h
let info=document.getElementById('info');info.textContent='Dashed = baseline frontier · Purple = with ARYM · Select any point for details'
for(let r of rows){let el=document.getElementById(r.method);el.onclick=el.onpointerenter=()=>info.textContent=r.method+' · '+Number(r.ratio).toFixed(3)+'× · '+Number(r.speed).toFixed(2)+' MB/s · '+Number(r.archive).toLocaleString()+' bytes'}
</script>''')
