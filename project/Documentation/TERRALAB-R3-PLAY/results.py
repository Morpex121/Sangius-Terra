from pathlib import Path
import math,statistics,csv,re,hashlib,sys,json,collections
B=Path(__file__).resolve().parent
D=Path('C:/Temp/TLR3A')/sys.argv[1]
A=D.parent/'A1'
U=D/'runs'
def read(p):return p.read_text(encoding='utf-8-sig',errors='replace')
def sha(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
stamp=read(D/'stamp.txt').strip()
def quant(values,q):
 return sorted(values)[math.ceil(len(values)*q)-1]
def logs(n):return read(U/n/'game.log')
def record(n):return json.loads(read(U/n/'run.json'))
def fps(f):
 h=list(csv.reader(read(f).splitlines()))
 # UE may append a counter after profiling starts. All original indices must remain stable.
 assert h[0]==h[-2][:len(h[0])]
 data=h[1:-2]
 def col(k):return [float(r[h[0].index(k)]) for r in data]
 a=col('FrameTime')
 assert len(a)==150 and min(a)>0
 return dict(frames=len(a),fps=1000*len(a)/sum(a),p50=quant(a,.50),p95=quant(a,.95),p99=quant(a,.99),worst=max(a),above33=sum(t>33.333 for t in a),tick95=quant(col('Exclusive/GameThread/Tickables'),.95),gt95=quant(col('GameThreadTime'),.95),gpu95=quant(col('GPUTime'),.95),series=a)
def profiles():
 for n in ('FIdle','FMix','VOff','VOn'):
  for i in range(1,4):
   k=n+str(i)
   if not (U/k/'run.json').is_file():continue
   assert sha(U/(k+'.commands'))==sha(A/'runs'/(k+'.commands'))
   for tag,root in [('A1',A),('Play',D)]:
    folder=root/'runs'/k
    t=read(folder/'game.log')
    f,=folder.rglob('Profile*.csv')
    yield dict(build=tag,id=k,group=n,**fps(f),breaks=t.count('UNIVFRACTURE '),fire=t.count('IGNITION Actor_'),contacts=max(map(int,re.findall(r'broadphase alive=(\d+)',t)),default=0),dropped=max(map(int,re.findall(r'droppedTotal=(\d+)',t)),default=0),cue=t.count('R3 native impact cue'),hits=re.findall(r'RUNECAST hit=([^\s]+)',t),csv=f.as_posix(),log=(folder/'game.log').as_posix())
def water(n):
 t=logs(n)
 a=[]
 for l in t.splitlines():
  if 'PersistentLevel.Actor_' in l and 'Profile = (MaterialName="Water"' in l:
   a.append(float(re.search(r'\bTemperature_K=([-\d.]+)',l)[1]))
 return a
def event(n):
 t=logs(n)
 return dict(n=n,spreads=t.count('kind=Spread '),burn=t.count('IGNITION Actor_'),contacts=t.count('kind=Contact '),fracture=t.count('UNIVFRACTURE '),hit=re.findall('RUNECAST hit=([^ ]+)',t))
def runs():
 for p in sorted(U.glob('*/run.json')):
  n=p.parent.name
  d=record(n)
  t=logs(n)
  assert d['verified'] and d['stamp']==stamp and stamp in t and d['map'] and d['d3d'] and not d['exit'] and not d['fault']
  if d['test']:assert d.get('state')=='Success'
  yield dict(**d,log=(p.parent/'game.log').as_posix(),errors=t.count(': Error:'),warnings=t.count(': Warning:'),**event(n))
def summary():
 m=list(profiles())
 for k in ('FIdle','FMix','VOff','VOn'):
  for build in ('A1','Play'):
   a=[x for x in m if x['group']==k and x['build']==build]
   if a: print(k,build,[(round(x['fps'],1),round(x['p95'],2),round(x['tick95'],2),x['breaks'],x['fire'],x['contacts'],round(x['worst'],1)) for x in a])
 for n in ['ECycle1','Kp11r1','Ks11r1','GInner1','GOuter1','EIce1']:
  if (U/n/'run.json').exists():print(n,water(n))
 print('runs',len(list(runs())))
if __name__=='__main__':summary()
