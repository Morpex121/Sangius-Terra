from extract import *
page="""<!doctype html><html lang="ru"><meta charset=utf-8><title>TerraLab R2 · журнал опытов</title>
<style>
body{background:#101820;color:#eef6fa;font:15px system-ui;margin:3vw}h1{font-size:30px;font-weight:550}
small,a{color:#8edfcf}p{color:#b7c8d6;max-width:85ch;line-height:1.55}input,select,button{background:#1d3446;border:1px solid #446074;padding:10px;color:white;border-radius:6px;margin:4px}section{overflow:auto;max-height:62vh;border:1px solid #31495a}table{border-collapse:separate;border-spacing:0;font:13px system-ui}th{position:sticky;top:0;background:#26465a}td,th{text-align:left;padding:9px;min-width:80px;max-width:420px;white-space:pre-wrap;overflow-wrap:anywhere;border-bottom:1px solid #294052}td{min-width:135px}tr:nth-child(even){background:#15232f}tr:hover{background:#254151}.ok{color:#82e1c0}.warn{color:#ffc488}
</style><small>ПОЛЕВОЙ ЖУРНАЛ  /  WIN64 DEVELOPMENT</small>
<h1>TerraLab R2 · физика и руны</h1>
<p>44 руны · 1 936 упорядоченных пар в предпросмотре · 41 пара на объектах через отладочную команду · 25 пар через стартовые клавиши. Коды PASS_RUNTIME относятся только к измеренной величине в выбранной таблице.</p>
<p><a href="REPORT.md">Отчёт</a>　<a href="MANUAL-PLAY-GUIDE-RU.md">Опыты для игрока</a>　<a href="SYSTEMS.md">Механика</a></p>
<select id="dataset"></select><input id="query" placeholder="Руна или код опыта"><select id="material"></select><select id="status"></select>
<p id="info"></p><section><table id="grid"></table></section>
<button id="prev">←</button><button id="next">→</button> <small id="pos"></small>
<script type="application/json" id="data">"""
js="""</script><script>
const db=JSON.parse(document.querySelector('#data').textContent), el=id=>document.getElementById(id);
let start=0,rows=[],cols=[];
function fill(id,a){el(id).replaceChildren(...a.map(t=>new Option(t,t)))}
fill('dataset',Object.keys(db));
function load(){
 const d=db[el('dataset').value];cols=d[0];rows=d.slice(1);
 const mats=new Set(),stats=new Set();
 for(const row of rows)for(const [i,c] of cols.entries()){
 if(c==='material')mats.add(row[i]);
 if(/status|preview/.test(c))for(const m of row[i].matchAll(/PASS_\\w+|FAIL|PARTIAL|BLOCKED|UNKNOWN|NOT_RUN/g))stats.add(m[0])}
 fill('material',['Все материалы',...mats]);fill('status',['Все статусы',...stats]);el('query').value='';reset()}
function reset(){start=0;draw()}
function draw(){
 const m=el('material'),s=el('status'),q=el('query').value.toLowerCase().trim();
 const list=rows.filter(r=>(!m.selectedIndex||r[cols.indexOf('material')]===m.value)&&(!s.selectedIndex||r.some((v,i)=>/status|preview/.test(cols[i])&&v.includes(s.value)))&&r.join(' ').toLowerCase().includes(q));
 const t=el('grid');t.replaceChildren();
 for(const r of [cols,...list.slice(start,start+40)]){
 let tr=t.insertRow();for(const v of r){let c=document.createElement(r===cols?'th':'td');c.textContent=v;
 if(v==='PASS_RUNTIME')c.className='ok';if(/^(PARTIAL|FAIL|UNKNOWN|BLOCKED|NOT_RUN)$/.test(v))c.className='warn';tr.append(c)}}
 el('info').textContent='Строк '+list.length+' из '+rows.length+' · исходные журналы C:/Temp/TLRA-01/ · прокрутка вправо открывает остальные столбцы';
 el('pos').textContent=(list.length?start+1:0)+'–'+Math.min(start+40,list.length);
 el('prev').disabled=!start;el('next').disabled=start+40>=list.length;t.parentElement.scrollTop=0}
el('dataset').onchange=load;for(const k of ['material','status','query'])el(k).oninput=reset;
el('prev').onclick=()=>{start-=40;draw()};el('next').onclick=()=>{start+=40;draw()};load();
</script></html>"""
tables={}
for path in sorted(A.glob('*.csv'),key=lambda p:(p.name!='RUNE-INPUT.csv',p.name)):
 rows=list(csv.reader(read(path).splitlines()))
 need(all(len(x)==len(rows[0]) for x in rows),path)
 tables[path.stem]=rows
with (A/'index.html').open('x',encoding='utf8') as f:
 f.write(page+json.dumps(tables,ensure_ascii=False).replace('<','\\u003c')+js)
print({k:len(v)-1 for k,v in tables.items()})
