#!/usr/bin/env python3
"""Generate INTERACTION-GRAPH.html: interactive system selector showing real
links (from INTERACTION-MATRIX.csv), experiments, defects, coverage."""
import csv
import json
from pathlib import Path

PKG = Path(r"C:\Users\Hasee\Desktop\projekt\Game-CSVRD1\Game\docs\TERRALAB-CROSS-SYSTEM-VALIDATION-RD-1")
matrix = list(csv.DictReader((PKG / "INTERACTION-MATRIX.csv").open(encoding="utf-8")))
coverage = list(csv.DictReader((PKG / "COVERAGE.csv").open(encoding="utf-8")))
defects = list(csv.DictReader((PKG / "DEFECTS.csv").open(encoding="utf-8")))
exp = json.loads((PKG / "RESULTS/experiments.json").read_text(encoding="utf-8"))

SYS = {r["system"]: r["name"] for r in coverage}
data = {"systems": SYS, "matrix": matrix, "coverage": coverage, "defects": defects,
        "experiments": exp.get("base", {}).get("experiments", []),
        "e10": exp.get("E10", {}), "mutations": exp.get("mutations", []),
        "production": exp.get("production", "")}

html = """<!DOCTYPE html>
<html lang="ru"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>TerraLab — Cross-System Validation RD-1</title>
<style>
:root{--bg:#0f1419;--panel:#1a2129;--fg:#e6edf3;--mut:#8b98a5;--acc:#58a6ff;--ok:#3fb950;--warn:#d29922;--bad:#f85149;--part:#bc8cff}
*{box-sizing:border-box}body{margin:0;font:14px/1.5 system-ui,Segoe UI,Roboto,sans-serif;background:var(--bg);color:var(--fg)}
header{padding:18px 24px;background:var(--panel);border-bottom:1px solid #2d333b}
h1{margin:0 0 4px;font-size:20px}.sub{color:var(--mut);font-size:13px}
.wrap{display:flex;flex-wrap:wrap;gap:16px;padding:20px 24px;max-width:1400px;margin:0 auto}
.col{flex:1 1 340px;min-width:300px}
.card{background:var(--panel);border:1px solid #2d333b;border-radius:10px;padding:16px;margin-bottom:16px}
.card h2{margin:0 0 12px;font-size:15px;color:var(--acc)}
select{width:100%;padding:9px;background:#0d1117;color:var(--fg);border:1px solid #30363d;border-radius:6px;font-size:14px}
table{width:100%;border-collapse:collapse;font-size:12.5px}
th,td{text-align:left;padding:6px 8px;border-bottom:1px solid #21262d;vertical-align:top}
th{color:var(--mut);font-weight:600}
.badge{display:inline-block;padding:1px 7px;border-radius:10px;font-size:11px;font-weight:600;white-space:nowrap}
.b-ok{background:#12261a;color:var(--ok)}.b-part{background:#2a2140;color:var(--part)}
.b-bad{background:#2d1416;color:var(--bad)}.b-warn{background:#2b2110;color:var(--warn)}
.b-mut{background:#21262d;color:var(--mut)}
.link-row{cursor:default}.link-row:hover{background:#21262d}
.small{color:var(--mut);font-size:12px}.mono{font-family:ui-monospace,Consolas,monospace;font-size:12px}
.stat{display:flex;gap:18px;flex-wrap:wrap;margin:8px 0}
.stat div{background:#0d1117;border:1px solid #30363d;border-radius:8px;padding:8px 14px}
.stat b{display:block;font-size:20px;color:var(--acc)}.stat span{font-size:11px;color:var(--mut)}
.scroll{overflow-x:auto}.legend span{margin-right:12px}
#graph{width:100%;height:340px;background:#0d1117;border-radius:8px;border:1px solid #30363d}
.node{cursor:pointer}.node:hover circle{stroke-width:3}
</style></head><body>
<header><h1>TerraLab — Cross-System Validation RD-1</h1>
<div class="sub">Независимая верификация · production <span class="mono" id="prod"></span> · Qwen · 29.12.2026 · статусы по evidence, без непроверенных PASS</div></header>
<div class="wrap">
<div class="col" style="flex:2 1 600px">
<div class="card"><h2>Обзор</h2><div class="stat" id="stats"></div>
<div class="small legend">Верификация связей:
<span class="badge b-ok">CONFIRMED</span><span class="badge b-warn">DRIFT</span>
<span class="badge b-mut">UNVERIFIED</span><span class="badge b-bad">ABSENT</span></div></div>
<div class="card"><h2>Граф систем (клик = выбор)</h2><svg id="graph" viewBox="0 0 600 340"></svg></div>
<div class="card"><h2>Связи выбранной системы</h2>
<select id="sys"></select>
<div class="scroll" style="margin-top:12px"><table id="links"><thead><tr>
<th>Напр.</th><th>Система</th><th>Статус атласа</th><th>Верификация</th><th>Величина</th><th>Механизм</th><th>Общий мир</th></tr></thead><tbody></tbody></table></div></div>
</div>
<div class="col">
<div class="card"><h2>Эксперименты E01–E12</h2><table id="exp"><tbody></tbody></table>
<div class="small" style="margin-top:8px">Мутации: <b id="mut"></b> · E10: <span id="e10"></span></div></div>
<div class="card"><h2>Покрытие системы</h2><div id="cov"></div></div>
<div class="card"><h2>Дефекты системы</h2><div id="def"></div></div>
<div class="card"><h2>Все дефекты (9)</h2><div class="scroll"><table id="alldef"><tbody></tbody></table></div></div>
</div></div>
<script>
const DATA = __DATA__;
const $=s=>document.querySelector(s);
const badge=(t,c)=>`<span class="badge ${c}">${t}</span>`;
function vclass(v){if(v.startsWith('CONFIRMED_CODE_DRIFT'))return'b-warn';if(v.startsWith('CONFIRMED'))return'b-ok';if(v==='ABSENT_CONFIRMED')return'b-bad';return'b-mut';}
function sclass(s){if(s==='PASS_STANDALONE'||s==='PASS_RUNTIME')return'b-ok';if(s==='PARTIAL')return'b-part';if(s==='FAIL_REAL')return'b-bad';if(s==='NOT_IMPLEMENTED')return'b-bad';return'b-mut';}
$('#prod').textContent=DATA.production;
// stats
const m=DATA.matrix;const conf=m.filter(r=>r.my_verification.startsWith('CONFIRMED')).length;
const world=m.filter(r=>r.link_exercised_in_shared_world==='True'||r.link_exercised_in_shared_world==='true').length;
$('#stats').innerHTML=`<div><b>${m.length}</b><span>связей</span></div><div><b>${conf}</b><span>подтверждено в коде</span></div><div><b>${world}</b><span>в общем мире</span></div><div><b>${DATA.experiments.length}</b><span>экспериментов</span></div><div><b>${DATA.defects.length}</b><span>дефектов</span></div>`;
// selector
const sel=$('#sys');Object.entries(DATA.systems).forEach(([k,v])=>{const o=document.createElement('option');o.value=k;o.textContent=`${k} — ${v}`;sel.appendChild(o);});
// experiments
$('#exp tbody').innerHTML=DATA.experiments.map(e=>`<tr><td class="mono">${e.experiment}</td><td>${badge(e.status,sclass(e.status))}</td><td class="small">${e.note||''}</td></tr>`).join('');
const mc=DATA.mutations.filter(x=>x.caught).length;$('#mut').textContent=`${mc}/${DATA.mutations.length} caught`;
$('#e10').textContent=`${DATA.e10.status} (${DATA.e10.distinct_behaviors} поведения / ${DATA.e10.materials.length} материалов)`;
// all defects
$('#alldef tbody').innerHTML=DATA.defects.map(d=>`<tr><td class="mono">${d.id}</td><td>${badge(d.severity,d.severity==='high'?'b-bad':d.severity==='medium'?'b-warn':'b-mut')}</td><td class="small">${d.description.slice(0,120)}…</td></tr>`).join('');
// graph
const svg=$('#graph');const ids=Object.keys(DATA.systems);const cx=300,cy=170,R=130;
const pos={};ids.forEach((id,i)=>{const a=2*Math.PI*i/ids.length-Math.PI/2;pos[id]=[cx+R*Math.cos(a),cy+R*Math.sin(a)];});
let edges='';m.filter(r=>r.my_verification.startsWith('CONFIRMED')&&r.source!==r.target).forEach(r=>{const[a,b]=[pos[r.source],pos[r.target]];if(a&&b)edges+=`<line x1="${a[0]}" y1="${a[1]}" x2="${b[0]}" y2="${b[1]}" stroke="#30363d" stroke-width="1"/>`;});
let nodes=ids.map(id=>{const[x,y]=pos[id];return`<g class="node" data-id="${id}"><circle cx="${x}" cy="${y}" r="16" fill="#1f6feb" stroke="#58a6ff" stroke-width="1.5"/><text x="${x}" y="${y+4}" text-anchor="middle" fill="#fff" font-size="12" font-weight="700">${id}</text></g>`;}).join('');
svg.innerHTML=edges+nodes;
svg.querySelectorAll('.node').forEach(n=>n.addEventListener('click',()=>{sel.value=n.dataset.id;render();}));
function render(){const id=sel.value;
const out=m.filter(r=>r.source===id),inc=m.filter(r=>r.target===id);
const rows=[...out.map(r=>({dir:'→',other:r.target,...r})),...inc.map(r=>({dir:'←',other:r.source,...r}))];
$('#links tbody').innerHTML=rows.map(r=>`<tr class="link-row"><td>${r.dir}</td><td><b>${r.other}</b> ${DATA.systems[r.other]||''}</td><td class="small">${r.atlas_status}</td><td>${badge(r.my_verification,vclass(r.my_verification))}</td><td class="small">${r.quantity_real==='True'||r.quantity_real==='true'?r.quantity:'—'}</td><td class="small">${r.mechanism}</td><td>${(r.link_exercised_in_shared_world==='True'||r.link_exercised_in_shared_world==='true')?badge('да','b-ok'):badge('нет','b-mut')}</td></tr>`).join('');
const c=DATA.coverage.find(x=>x.system===id);
$('#cov').innerHTML=c?`<div class="small"><b>${c.name}</b><br>Эксперимент: ${c.standalone_experiment}<br>Общий мир: ${c.shared_world_ue_tests}<br>Пробелы: ${c.gaps}<br>Итог: ${badge(c.overall,sclass(c.overall)==='b-ok'?'b-ok':c.overall==='NOT_IMPLEMENTED'?'b-bad':'b-part')}</div>`:'';
const ds=DATA.defects.filter(d=>d.system.includes(id));
$('#def').innerHTML=ds.length?ds.map(d=>`<div style="margin-bottom:8px">${badge(d.id,'b-bad')} <span class="small">${d.description}</span><br><span class="small mono">${d.location}</span></div>`).join(''):'<div class="small">Нет дефектов, специфичных для системы (см. общий список).</div>';
svg.querySelectorAll('.node circle').forEach(ci=>{const gid=ci.parentNode.dataset.id;ci.setAttribute('fill',gid===id?'#da3633':'#1f6feb');});
}
sel.addEventListener('change',render);sel.value='F';render();
</script></body></html>"""
html = html.replace("__DATA__", json.dumps(data, ensure_ascii=False))
(PKG / "INTERACTION-GRAPH.html").write_text(html, encoding="utf-8")
print("HTML written:", (PKG / "INTERACTION-GRAPH.html").stat().st_size, "bytes")
