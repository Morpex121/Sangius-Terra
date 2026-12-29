from results import *
import base64, html
from zones import zones
from rubric import systems,lab,rpg
def num(x):return f'{x:.2f}'.replace('.',',')
def mean(v):return statistics.mean(v)
def key(s):return ' '.join('<kbd>'+x+'</kbd>' for x in s.split())
def pic(n,title,pattern='*.png'):
 p=next(iter(sorted((U/n).rglob(pattern))),None)
 if not p:return ''
 data=base64.b64encode(p.read_bytes()).decode('ascii')
 return f'<figure><img alt="{title}" loading="lazy" src="data:image/png;base64,{data}"><figcaption>{title} · {n}</figcaption></figure>'
def table(head,rows):
 return '<div class="grid"><table><thead><tr>'+''.join('<th>'+v+'</th>' for v in head)+'</tr></thead><tbody>'+''.join('<tr>'+''.join('<td>'+str(c)+'</td>' for c in r)+'</tr>' for r in rows)+'</tbody></table></div>'
def score(rows):
 return round(sum(r[1] for r in rows)*25/len(rows),2)
def marks(rows):
 return f'{sum(r[1] for r in rows)} из {len(rows)*4}'
def scorecard(title,rows):
 v=score(rows)
 return f'<article><small>{title}</small><div class="number">{num(v).rstrip("0").rstrip(",")}%</div><div class="bar"><i style="width:{v}%"></i></div>{marks(rows)} баллов · {len(rows)} критериев</article>'
def audit(title,rows):
 h=f'<details><summary>{title} · {marks(rows)} баллов</summary>'
 for name,points,desc,src in rows:
  state='full' if points==4 else 'some' if points else 'no'
  cls='' if points==4 else 'warn' if points else 'off'
  h+=f'<article data-state="{state}"><span class="pill {cls}">{points} / 4</span> <b>{name}</b><br>{desc}<br><span class="muted">{src}</span></article>'
 return h+'</details>'
def assess():
 m=list(profiles())
 assert len(m)==24
 a=list(runs())
 assert all(d['n']==d['id'] for d in a)
 for n,expected in {'Kp11r1':[293,375.06],'Ks11r1':[293,325.82,358.65],'ECycle1':[293,260.18,293,260.18,293,293],'EIce1':[293,260.18,342.24,342.24],'GInner1':[293,375.06,375.06],'GOuter1':[293,293,293]}.items():
  values=water(n)
  assert len(values)==len(expected) and max(abs(x-y) for x,y in zip(values,expected))<.01,(n,values)
 for n in ('NFire1','NShot1'):assert event(n)['spreads']>0
 for n in ('NIdle1','NCold1'):assert event(n)['spreads']==0
 assert record('W1Phase1')['pid']!=record('W1Phase2')['pid']
 return m,a
names=dict(Forest='Лес',Mountain='Гора',Lake='Берег',Basalt='Базальт',Meadow='Луг',Rim='Край',Ford='Брод',Lava='Лава')
def survey():
 rows=[]
 for k,(x,y,z,yaw) in zones.items():
  n='NFordLate' if k=='Ford' else 'NWalk'+k
  if not (U/n/'run.json').is_file():continue
  t=logs(n)
  def triplet(label):
   return [tuple(map(float,v)) for v in re.findall(r'TestRoomPlayerCharacter_.*?\.'+label+r' = \(X=([-\d.]+),Y=([-\d.]+),Z=([-\d.]+)\)',t)]
  loc=triplet('CollisionCylinder.RelativeLocation')
  vel=triplet('CharMoveComp.Velocity')
  mode=re.findall(r'TestRoomPlayerCharacter_.*?\.CharMoveComp.MovementMode = (\w+)',t)
  near=len(loc)>=3 and all(math.dist((i/100,j/100),(x,y))<3 for i,j,h in loc[-2:])
  stable=near and len(vel)>=3 and len(mode)>=3 and all('Walking' in v for v in mode[-2:]) and all(abs(v[2])<1 for v in vel[-2:]) and abs(loc[-1][2]-loc[-2][2])<1
  hits=re.findall(r'RUNECAST hit=(\w+).*?effect=(\d+)',t)
  cast='нет попадания' if not hits else hits[-1][0].split('_')[0]+' · '+hits[-1][1]
  rows.append(dict(name=names[k],id=n,xy=f'{x} / {y}',near=near,stable=stable,loc=loc,vel=vel,mode=mode,cast=cast))
 return rows
def extend(rows):
 for r in rows:
  label='Опора и каст · '+r['name']
  why=('Два снимка ходьбы с устойчивой высотой. ' if r['stable'] else 'Устойчивая опора не подтверждена. ')+r['cast']+'. Путь от старта не пройден.'
  lab.append((label,2 if r['stable'] and r['cast'].endswith(' · 1') else 1 if r['near'] else 0,why,r['id']))
def perf(m):
 labels={'FIdle':'Покой','FMix':'Смешанный тест','VOff':'Каст без маркера','VOn':'Каст с маркером'}
 def values(k,b,f):return [r[f] for r in m if r['group']==k and r['build']==b]
 a=[]
 for k,label in labels.items():
  def med(b,f):return num(statistics.median(values(k,b,f)))
  a.append([label,med('A1','fps'),med('Play','fps'),med('A1','p95'),med('Play','p95'),med('Play','tick95'),num(max(values(k,'Play','worst')))])
 h=table(['Режим','R3 FPS','Play FPS','R3 p95','Play p95','Tickables p95','Пик Play'],a)
 choices=''.join(f'<option value="{k}{i}">{label} · {i}</option>' for k,label in reversed(list(labels.items())) for i in [1,2,3])
 return h+f'''<div class="graph"><select id="run" aria-label="Сценарий">{choices}</select>
 <span style="color:#ebae74"> ━ R3</span> <span style="color:#a0e2bf"> ━ Play</span> · мс / кадр
 <svg id="chart" role="img" aria-label="Время каждого из 150 кадров" viewBox="0 0 1000 288"></svg><p id="caption" class="muted"></p></div>'''
