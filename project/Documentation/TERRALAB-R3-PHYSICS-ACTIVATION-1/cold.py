from pathlib import Path
import math,re,csv,sys,json
from collections import Counter
B=Path(__file__).resolve().parent
D=Path('C:/Temp/TLR3A')/sys.argv[1]
U=D/'runs'
def states(p):
 out={}
 for line in p.read_text(encoding='utf-8-sig',errors='replace').splitlines():
  if 'R3_COLD stage=' not in line:continue
  row=dict(re.findall(r'(\w+)=(\S+)',line))
  assert row['id'] not in out
  out[row['id']]=row
 return out
def compare():
 for a in sorted(U.glob('W*Phase1/game.log')):
  n=a.parent.name[1:-6]
  b=U/('W'+n+'Phase2')/'game.log'
  if not b.exists():continue
  x,y=states(a),states(b)
  assert len(x)>1 and len(y)>1
  pid=[json.loads((p.parent/'run.json').read_text())['pid'] for p in (a,b)]
  assert pid[0]!=pid[1]
  for i in sorted(set(x)|set(y)):
   for k,tol in dict(phase=0,kg=1e-5,K=.01,H=1.,x=.1,v=.1,omega=.001,bounds=.1).items():
    s=x.get(i,{}).get(k,'')
    t=y.get(i,{}).get(k,'')
    err=math.dist(list(map(float,s.split(','))),list(map(float,t.split(',')))) if s and t else None
    yield dict(run=n,id=i,field=k,before=s,after=t,error=err,oracle=tol,path='packaged test world',pid=pid,status='FAIL' if err is None or err>tol else 'PASS_SCOPED',log=a.parent.name+'/game.log '+b.parent.name+'/game.log')
if __name__=='__main__':
 data=list(compare())
 print(Counter((x['field'],x['status']) for x in data))
 if data:
  with (B/'COLD.csv').open('x',encoding='utf8',newline='') as f:
   w=csv.DictWriter(f,fieldnames=data[0],lineterminator='\n');w.writeheader();w.writerows(data)
