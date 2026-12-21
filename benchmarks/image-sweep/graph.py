import csv,json
from pathlib import Path
data={}
for r in csv.DictReader(open('scores.csv')):
 for c in ['encode','decode','roundtrip']:
  if c!='encode' and r['group']!='all':continue
  data.setdefault((r['group'] if r['group']!='all' else c),[]).append([r['method'],float(r[c]),float(r['ratio']),float(r[c+'_min']),float(r[c+'_max'])])
html="""<!DOCTYPE html><meta charset="utf-8"><meta name="viewport" content="width=device-width"><style>
body{margin:0;font:14px var(--font-sans,system-ui);color:var(--foreground,#222)}header,footer{display:flex;align-items:center;gap:12px;flex-wrap:wrap}select{font:inherit;color:inherit;background:var(--card,white);border:1px solid var(--border,#aaa);border-radius:6px;padding:5px}small{color:var(--muted-foreground,#777)}svg{width:100%;height:335px;display:block}text{font:12px var(--font-sans,system-ui);fill:currentColor}#info{min-height:38px;font-variant-numeric:tabular-nums}b{color:var(--chart-4,#9854df)}circle{cursor:pointer}</style>
<header><select id="set"></select><small>Higher and farther right is better</small></header>
<svg id="plot"></svg><div id="info"></div><footer><b>● ARYM</b><span>◌ Comparisons</span><small id="count"></small></footer>
<script>const data=DATA,sel=document.querySelector('select'),s=document.querySelector('svg'),info=document.querySelector('#info')
for(const [k,v] of Object.entries({roundtrip:'Compress + decompress · 773 images',encode:'Encode · 773 images',decode:'Decode · 773 images', common:'Encode · 772 images every codec handles',new:'Encode · outside original sample',pro:'Encode · CLIC Professional',photo_tecnick:'Encode · Tecnick',screenshot_game:'Encode · games',screenshot_web:'Encode · web'}))if(data[k])sel.add(new Option(v,k))
function paint(){
let rows=data[sel.value].slice().sort((a,b)=>b[1]-a[1]||b[2]-a[2]),w=s.getBoundingClientRect().width,H=286,L=42,R=w-14,ours=r=>r[0].startsWith('ARYM-'),c='var(--chart-4,#9854df)',grid='var(--border,#ddd)',lo=Math.floor(Math.min(...rows.map(r=>r[2]))*4)/4-.07,hi=Math.max(...rows.map(r=>r[2]))+.2,step=hi-lo>2.5?1:.5,min=Math.min(...rows.map(r=>r[1]))*.87,max=Math.max(...rows.map(r=>r[1]))*1.12,X=v=>L+Math.log(v/min)/Math.log(max/min)*(R-L),Y=v=>H-(v-lo)/(hi-lo)*(H-24)
let a='',txt=(x,y,t,anchor='middle')=>a+='<text x="'+x+'" y="'+y+'" text-anchor="'+anchor+'">'+t+'</text>'
txt(L,13,'Compression ratio ↑','start')
for(let i=Math.ceil(lo/step)*step;i<hi;i+=step){a+='<path d="M'+L+' '+Y(i)+'H'+R+'" stroke="'+grid+'"/>';txt(L-5,Y(i)+4,i+'×','end')}
for(let i of [.1,.2,.5,1,2,5,10,20,50,100,200,500])if(i>=min&&i<=max)txt(X(i),303,i)
txt((L+R)/2,327,'Speed (MP/s, log scale) →')
function line(rr,color,dash){let top=0,pts=[];for(let r of rr)if(r[2]>top){top=r[2];pts.push(X(r[1])+','+Y(top))}a+='<polyline fill="none" stroke="'+color+'" stroke-width="2" stroke-dasharray="'+dash+'" points="'+pts.join(' ')+'"/>'}
line(rows,c,'none');line(rows.filter(r=>!ours(r)),'currentColor','3 4')
let ordered=rows.sort((a,b)=>ours(a)-ours(b))
for(let r of ordered)if(ours(r))a+='<path d="M'+X(r[3])+' '+Y(r[2])+'H'+X(r[4])+'" stroke="'+c+'" stroke-width="2"/>'
for(let r of ordered)a+='<circle cx="'+X(r[1])+'" cy="'+Y(r[2])+'" r="'+(ours(r)?5:3.6)+'" stroke="var(--background,white)" fill="'+(ours(r)?c:'currentColor')+'" opacity="'+(ours(r)?1:.66)+'"/>'
const J='JPEG XL ',labels={roundtrip:[['ARYM-quick','ARYM Quick',0,-14,'middle'],['ARYM-fused','ARYM Fused',2,-14,'start'],['ARYM-fast','ARYM Fast',2,25,'middle'],['JXL013-e7',J+'e7',9,-6,'start'],['JXL013-e5',J+'e5',0,-12,'middle'],['JXL013-e4',J+'e4',-4,24,'middle'],['JXL013-e3',J+'e3',-8,24,'middle'],['JXL013-e2',J+'e2',12,-8,'start'],['flz_med_zstd1','Filter + Zstd',0,-12,'middle'],['zpng','Zpng',0,-12,'middle']],
encode:[['ARYM-quick','ARYM Quick',0,-14,'middle'],['ARYM-fused','ARYM Fused',2,-14,'start'],['ARYM-fast','ARYM Fast',12,2,'start'],['JXL013-e7',J+'e7',9,-6,'start'],['JXL013-e5',J+'e5',0,-12,'middle'],['JXL013-e4',J+'e4',6,-9,'start'],['JXL013-e3',J+'e3',-8,24,'middle'],['JXL013-e2',J+'e2',0,25,'middle'],['flz_med_zstd1','Filter + Zstd',0,-12,'middle'],['JXL013-e1',J+'e1',-10,16,'end']]}
if(w>490)for(let [key,label,dx,dy,anchor] of labels[sel.value]||[]){const r=rows.find(t=>t[0]==key);if(r)txt(X(r[1])+dx,Y(r[2])+dy,label,anchor)}
s.innerHTML=a
function show(r){info.textContent=r[0]+' · '+r[2].toFixed(3)+'× · '+r[1].toFixed(1)+' MP/s · range '+r[3].toFixed(1)+'–'+r[4].toFixed(1)}
s.querySelectorAll('circle').forEach((d,i)=>d.onpointerenter=d.onclick=()=>show(ordered[i]))
show(rows.find(r=>r[0]=='ARYM-quick')||rows[0])
document.querySelector('#count').textContent=rows.length+' settings · dashed line excludes ARYM'
}sel.value='roundtrip';sel.onchange=paint;window.onresize=paint;paint()</script>"""
Path('frontier.html').write_text(html.replace('DATA',json.dumps(data)))
