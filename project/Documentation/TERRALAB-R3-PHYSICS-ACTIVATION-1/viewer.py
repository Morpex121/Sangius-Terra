from pathlib import Path
import csv,json
B=Path(__file__).parent
db={}
for f in sorted(B.glob('*.csv')):
 with f.open(encoding='utf-8-sig',newline='') as h:db[f.stem]=list(csv.DictReader(h))
with (B/'index.html').open('x',encoding='utf8') as f:
 f.write("""<!doctype html><html lang="ru"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>TerraLab · R3</title>
<style>body{background:#101b22;color:#e3eff4;font:16px/1.5 system-ui;margin:3vw}a,h1,b{color:#8ee9c3}h1{margin-bottom:0}nav,section{display:flex;gap:14px;flex-wrap:wrap;margin:15px 0}article{background:#192e37;padding:16px;flex:1;min-width:190px;border-radius:12px}select,input,button{padding:9px;border-radius:6px;border:0;background:#def2ef;color:#143545}main{overflow:auto;max-height:58vh}table{border-collapse:collapse;font:13px monospace}td,th{padding:8px;min-width:100px;max-width:380px;overflow-wrap:anywhere;border-bottom:1px solid #33515c;text-align:left;vertical-align:top}th{position:sticky;top:0;background:#27515c}tr:hover{background:#1d3540}.FAIL{color:#ffac82}.PASS_SCOPED{color:#8ee9c3}</style>
<h1>TerraLab · R3</h1>Win64 Development · 7f8d57cd · <a href="MANUAL-PLAY-GUIDE-RU.md">Управление</a> · <a href="REPORT.md">Отчёт</a>
<section><article><b>1 1 Q</b><br>375,06 K · газ</article><article><b>1 Q → 1 Q</b><br>358,65 K · жидкость</article><article><b>2 Q → 1 1 Q</b><br>342,24 K · лёд растаял</article></section>
<nav><select id="data" aria-label="Таблица"></select><select id="status" aria-label="Статус"></select><input id="q" placeholder="Поиск по строке"><button id="prev">←</button><button id="next">→</button><span id="count"></span></nav><main><table id="t"></table></main>
<script>const db="""+json.dumps(db,ensure_ascii=False).replace('<','\\u003c')+""";
const get=id=>document.getElementById(id),d=get('data'),s=get('status'),q=get('q'),t=get('t')
for(const k in db)d.add(new Option(k,k))
d.value='TRANSFER'
let start=0
function show(reset=true){
 if(reset)start=0
 const rows=db[d.value],cols=Object.keys(rows[0]),xs=rows.filter(x=>(!s.value||x.status===s.value)&&Object.values(x).join(' ').toLowerCase().includes(q.value.toLowerCase()))
 t.replaceChildren()
 const head=t.insertRow()
 for(const k of cols)head.appendChild(document.createElement('th')).textContent=k
 for(const x of xs.slice(start,start+50)){const tr=t.insertRow();for(const k of cols){const td=tr.insertCell();td.textContent=x[k];if(k==='status')td.className=x[k]}}
 get('prev').disabled=!start;get('next').disabled=start+50>=xs.length
 get('count').textContent=(xs.length?start+1:0)+'–'+Math.min(xs.length,start+50)+' / '+xs.length
}
function change(){s.replaceChildren(new Option('Все статусы',''));for(const v of new Set(db[d.value].map(r=>r.status)))s.add(new Option(v,v));q.value='';show()}
d.onchange=change;s.onchange=q.oninput=()=>show()
get('prev').onclick=()=>{start-=50;show(false)}
get('next').onclick=()=>{start+=50;show(false)}
change()</script></html>
""")
