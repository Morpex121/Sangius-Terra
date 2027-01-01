const $=id=>document.getElementById(id)
for(const el of document.querySelectorAll('figure img')){
 el.tabIndex=0
 el.onclick=()=>{$('big').src=el.src;$('big').alt=el.alt;$('lightbox').showModal()}
 el.onkeydown=e=>{if(e.key==='Enter')el.click()}
}
$('lightbox').onclick=()=>$('lightbox').close()
const num=x=>x.toLocaleString('ru-RU',{maximumFractionDigits:2})
function plot(){
 const id=$('run').value,a=profiles.filter(x=>x.id===id)
 const max=Math.ceil(Math.max(...a.flatMap(x=>x.series))/10)*10
 let s=''
 for(let i=0;i<5;i++){
  const y=20+55*i
  s+='<path stroke="#33494d" d="M75 '+y+' H970"/><text x="60" text-anchor="end" y="'+(y+5)+'" fill="#aac0c1">'+num(max*(4-i)/4)+'</text>'
 }
 for(const i of [1,30,60,90,120,150])s+='<text x="'+(75+895*(i-1)/149)+'" y="270" text-anchor="middle" fill="#aac0c1">'+i+'</text>'
 for(const x of a){
  const pts=x.series.map((t,i)=>(75+i*895/149)+','+(240-220*t/max)).join(' ')
  s+='<polyline stroke="'+(x.build==='A1'?'#ebae74':'#a0e2bf')+'" stroke-width="2.4" fill="none" points="'+pts+'"/>'
 }
 $('chart').innerHTML=s
 $('caption').textContent=a.map(x=>x.build+' · '+num(x.fps)+' FPS · p95 '+num(x.p95)+' мс · '+x.above33+' кадров дольше 33,3 мс · '+x.breaks+' разрушений').join('   /   ')
}
$('run').onchange=plot;plot()
for(const b of document.querySelectorAll('[data-mode]'))b.onclick=()=>{
 for(const a of document.querySelectorAll('[data-mode]'))a.classList.toggle('active',a===b)
 for(const x of document.querySelectorAll('[data-state]'))x.hidden=b.dataset.mode!=='all'&&b.dataset.mode!==x.dataset.state
}
