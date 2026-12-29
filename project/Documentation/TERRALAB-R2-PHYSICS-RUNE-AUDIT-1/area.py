from extract import *
def area(tag):
 t=checked(tag)
 _,a=actors(t)
 hit=re.findall(r'RUNECAST hit=(\w+) lead=\d+ n=\d+ .*?impact=X=([-\d.]+) Y=([-\d.]+) Z=([-\d.]+)',t)
 for obj,p in a.items():
  if not p['Profile'] or not p['RelativeLocation']:continue
  mat=re.search('MaterialName="([^"]+)"',p['Profile'][0][1])[1]
  pos=p['RelativeLocation'][0][1]
  tags=t.split(obj+'.Tags =')[-1].splitlines()[1:]
  flags=[]
  for l in tags:
   if not re.search(r'\]\s*\d+: ',l):break
   flags.append(l.split(': ')[-1])
  if 'RuneWorldThermalTarget' not in flags:continue
  profile=[dict(re.findall(r'(\w+)=([^,()]+)',v)) for f,v,n in p['Profile']]
  seq=[number(z['Temperature_K']) for z in profile]
  phases=[z['Phase'] for z in profile]
  src=[re.search(r'"Cast",\s*([-\d.]+)',v) for f,v,n in p['MagicInjectionJBySource']]
  ledger=[number(m[1]) if m else 0 for m in src]
  dist=[round(math.dist(pos,tuple(map(float,h[1:]))),4) for h in hit]
  direct=[h[0]==obj for h in hit]
  change=abs(seq[-1]-seq[0])>.01
  status='PARTIAL'
  if tag.endswith('0'):status='PASS_RUNTIME' if not hit and not change else 'FAIL'
  elif len(hit)==1 and len(ledger)==1:
   if direct[0] or dist[0]<499:status='PASS_RUNTIME' if change and ledger[0]>.1 else 'FAIL'
   elif dist[0]>501:status='PASS_RUNTIME' if not change and abs(ledger[0])<=.1 else 'FAIL'
  yield dict(id=tag,actor=obj,material=mat,tags='|'.join(flags),xyz_cm=pos,mass_kg=p['MassKg'][0][1],hits=hit,direct=direct,dist_cm=dist,T_K=seq,phase=phases,cast_J=ledger,status=status,scope='G preregistered' if tag.startswith('G') else 'E exploratory',log=tag+'/game.log')
def sweep():
 for d in sorted(R.glob('[EG]*/run.json')):
  yield from area(d.parent.name)
if __name__=='__main__':table(A/'AREA.csv',sweep())
