from analyze import *
sets={}
for g,n,b,r,s,k,doms in allpoints:
 sets.setdefault(g,{})[n]=[b,s,r,k]
names={'inaugural':'Inaugural','state_union':'State of the Union','webtext':'WebText','gutenberg':'NLTK Gutenberg','Gutenberg novels':'Gutenberg novels','WMT13 combined':'WMT13'}
out=[]
for g,d in sets.items():
 a,s,r,k=d['Layout2']
 n=min((n for n in d if not ours(n) and d[n][1]>=s),key=lambda n:d[n][0])
 b,t,_,_=d[n]
 out.append([names.get(g,g),n,100*(1-a/b),s,t,a,b,r])
out.sort(key=lambda x:-x[2])
with open(p/'margins.csv','w') as f:
 w=csv.writer(f);w.writerow(['group','rival','pct_smaller','adaptive_MBps','rival_MBps','adaptive_bytes','rival_bytes','adaptive_ratio']);w.writerows(out)
(p/'results.html').write_text("""<!doctype html><meta charset="utf-8"><style>
body{font:14px system-ui;margin:8px;color:var(--foreground,#292832);font-variant-numeric:tabular-nums}
h3{font-size:19px;margin:0 0 5px}p{margin:0 0 14px;opacity:.8;font-size:13px}
.row{display:grid;grid-template-columns: minmax(110px,1fr) 2fr 65px minmax(85px,.8fr);gap:8px;align-items:center;min-height:28px;font-size:13px}
.row:hover{background:#8881}.row>span:nth-child(3){text-align:right;font-weight:600}.row>span:last-child{text-align:right}
.bar{position:relative;height:100%;background:linear-gradient(to right, transparent calc(50% - .5px),#8888 calc(50% - .5px),#8888 calc(50% + .5px),transparent calc(50% + .5px))}
i{height:11px;position:absolute;top:calc(50% - 5.5px);border-radius:2px}
.head{font-size:11px;opacity:.8;border-bottom:1px solid #8885}.head span:nth-child(2){display:flex;justify-content:space-between}
#detail{font-size:12px;min-height:35px;padding-top:9px;border-top:1px solid #8885}
@media(max-width:520px){.row{grid-template-columns:95px 1fr 53px 68px;font-size:11px;gap:4px}.head{font-size:10px}}
</style><h3>ARYM Adaptive · archive size advantage</h3>
<p>Compared with the smallest rival archive at equal or higher round-trip speed</p>
<div class="row head"><span>Collection</span><span>Larger <b>Smaller</b></span><span>Margin</span><span>Rival</span></div>
<div id="rows"></div><div id="detail">Select any row to compare archive sizes and speeds.</div>
<script>const data="""+json.dumps(out)+"""
const scale=48/Math.max(...data.map(x=>Math.abs(x[2])))
for(let [g,n,v,s,t,a,b,r] of data){
let el=document.createElement('div');el.className='row';el.tabIndex=0
el.innerHTML='<span>'+g+'</span><div class="bar"><i style="background:'+(v>0?'#9871ed':'#e28a42')+';left:'+(50+Math.min(0,v*scale))+'%;width:'+Math.abs(v*scale)+'%"></i></div><span>'+(v>0?'+':'')+v.toFixed(2)+'%</span><span>'+n+'</span>'
el.onfocus=el.onclick=el.onpointerenter=()=>document.getElementById('detail').textContent=g+' · ARYM '+a.toLocaleString()+' bytes at '+s.toFixed(2)+' MB/s · '+n+' '+b.toLocaleString()+' bytes at '+t.toFixed(2)+' MB/s'
document.getElementById('rows').append(el)}
</script>""")
