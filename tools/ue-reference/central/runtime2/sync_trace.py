"""Parse raw UE trace, retain all observations and test old/new hypotheses."""
import hashlib, json, math, sys
from pathlib import Path
src, phase, dest=sys.argv[1:]
if phase not in ('baseline','control','fixed'): raise ValueError(phase)
raw=Path(src).read_bytes()
cases={}
closes={}
for line in raw.decode('utf-8-sig').splitlines():
    if 'LogTemp: Display: SYNC_CLOSE ' in line:
        entry=dict(t.split('=',1) for t in line.split('SYNC_CLOSE ')[1].split())
        idx=int(entry['i'])
        if idx in closes: raise ValueError('duplicate close')
        closes[idx]=entry
    marker='LogTemp: Display: SYNCTRACE '
    if marker not in line: continue
    row=dict(token.split('=',1) for token in line.split(marker)[1].split())
    case=cases.setdefault(int(row['i']),{})
    if row['event'] in case: raise ValueError('duplicate')
    case[row['event']]=row
errors=[]
jumps=[]
def check(value,why):
    if not value: errors.append([i,why])
def vec(row,name='actor'):
    return tuple(map(float,row[name].split(',')))
if set(cases)!=set(range(32 if phase=='baseline' else 48)): raise ValueError('missing cases')
if set(closes)!=set(range(24,32)): raise ValueError('close matrix incomplete')
for i,c in cases.items():
    if i in closes:
        check(closes[i]['accepted']==str(1-i%2) and closes[i]['error']==('CHAOS_INPUT_PENDING' if i%2 else ''),'admission')
    check(list(c)==['birth','pose','input','zero','step1','step2','step3'],'sequence')
    for key in ('session','uid','component','thread','w'):
        check(len({row[key] for row in c.values()})==1,key)
    for name,row in c.items():
        for key in ('root','bi','proxy'):
            check(math.dist(vec(row),vec(row,key))<=1e-6,name+' '+key)
    start=vec(c['zero'])
    step=vec(c['step1'])
    if math.dist(step,start)>100: jumps.append(i)
    teleported=i>=32 or i&4
    if teleported: check(math.dist(start,(22000,0,5000))<1e-6,'pose')
    expected=start
    if 32<=i<36 or (phase!='fixed' and 8<=i<32 and teleported):
        expected=vec(c['birth'])
    if i>=44: expected=(12345,40,6000)
    check(math.dist(step,expected)<1,'first step')
    prev=expected
    for n in (1,2,3):
        row=c['step'+str(n)]
        pos=vec(row)
        check(pos[0]>prev[0] if i&1 else abs(pos[0]-prev[0])<1e-6,'dx')
        check(pos[2]<prev[2] if i&2 else abs(pos[2]-prev[2])<1e-6,'dz')
        check(abs(pos[1]-prev[1])<1e-6,'dy')
        prev=pos
        vx,vy,vz=vec(row,'v')
        check(vx>0 if i&1 else abs(vx)<1e-6,'vx')
        check(vz<0 if i&2 else abs(vz)<1e-6,'vz')
        t,dt,asyncdt=map(float,row['time_dt_async'].split('/'))
        check(abs(dt-1/60)<1e-8 and abs(t-n/60)<1e-7,'dt')
        if phase=='fixed' and i<32: check(math.dist(vec(row),start)<5,'late jump')
out=dict(source=src,sha256=hashlib.sha256(raw).hexdigest(),phase=phase,closes=closes,jumps=jumps,errors=errors,cases=cases)
Path(dest).write_text(json.dumps(out),encoding='utf8')
print(phase,len(cases),jumps,len(errors),errors[:8])
if errors: sys.exit(1)
