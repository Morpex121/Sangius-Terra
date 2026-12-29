from extract import *
keyplan=json.loads(read(R/'keys.json'))
slots=['','Fehu','Isa','Raidho','Claw','Gebo']
def play(tag):
    text=checked(tag)
    lines=text.splitlines()
    q=[]
    for i,line in enumerate(lines):
        if '.Loadout.PendingChain =' not in line:continue
        queue=[]
        for l in lines[i+1:]:
            m=re.search(r'\]\s*\d+: \((.*Magnitude=[^)]+)',l)
            if not m:break
            name=re.search(r'ID=(\w+)',l,re.I)
            need('Magnitude=1.000000' in l,tag)
            queue.append(name[1] if name else 'Fehu')
        q.append(' '.join(queue))
    expected=keyplan[tag[:-2]]
    intended=[' '.join(slots[int(x)] for x in k) for k in expected]
    clipped=[' '.join(slots[int(x)] for x in k[-5:]) for k in expected]
    hits=re.findall(r'RUNECAST hit=(\w+) lead=(\d+) n=(\d+) effect=(\d+)',text)
    pre=re.findall(r'PersistentLevel\.(Actor_\d+)\.MaterialStateComponent_\d+\.Profile = \(MaterialName="Water",([^\n]+)',text)
    who={o for o,_ in pre}
    seq=[]
    for o,props in pre:
        p=dict(re.findall(r'(\w+)=([^,()]+)',props))
        seq.append(dict(K=number(p['Temperature_K']),phase=p['Phase'],H=number(p['InternalEnergy_J']),solid=number(p['SolidFraction'])))
    actor=next(iter(who),'?')
    status='PARTIAL'
    flags=[]
    if q!=clipped:flags.append('QUEUE')
    if len(who)!=1 or len(seq)!=max(2,len(expected)+1):flags.append('OBSERVATION')
    reached=len(hits)==len(expected) and all(o==actor and ids[int(i)]==c.split()[0] and int(n)==len(c.split()) for (o,i,n,_),c in zip(hits,clipped))
    if not reached:flags.append('NOT_REACHED')
    if re.search(r'RuneCaster: chain \d+ exceeds limits',text):flags.append('REJECTED_LENGTH')
    elif any('length' in x.lower() and 'reject' in x.lower() for x in lines):flags.append('REJECTED')
    res=[number(x) for x in re.findall(r'Resonance.CurrentChannel = ([\d.]+)',text)]
    angle=re.findall(r'ControlRotation = \(Pitch=([-\d.]+),Yaw=([-\d.]+)',text)
    ledger=[]
    for l in lines:
        if actor+'.RunePhysicsComponent_' in l and 'MagicInjectionJBySource =' in l:
            m=re.search(r'"Cast",\s*([-\d.]+)',l)
            ledger.append(number(m[1]) if m else 0.)
    if len(ledger)!=len(expected):flags.append('LEDGER_MISSING')
    initial=seq[0] if seq else {}
    end=seq[-1] if seq else {}
    h0=(2217.*273.+350016.+4217.*20.) if initial.get('H')==0 and initial.get('K')==293. else initial.get('H')
    if not flags:
        for i,j in enumerate(ledger):
            if seq[i+1]['H']>0 and abs(seq[i+1]['H']-h0-j)>1:flags.append('LEDGER_GAP')
        if not expected:
            status='PASS_RUNTIME' if initial==end and not hits else 'FAIL'
        elif not flags and any(abs(x['K']-initial['K'])>.01 or x['phase']!=initial['phase'] for x in seq):
            status='PASS_RUNTIME'
        elif 'LEDGER_GAP' in flags:status='FAIL'
        else:flags.append('NO_THERMAL_CHANGE')
    if 'NOT_REACHED' in flags:status='NOT_RUN'
    return dict(id=tag,input=' then '.join('+'.join(k)+' Q' for k in expected) or 'idle',intended=' -> '.join(intended),queue=' -> '.join(q),
       actor=actor,hits=hits,pitch_yaw=angle,R=res,T_K=[x['K'] for x in seq],phase=[x['phase'] for x in seq],solid=[x['solid'] for x in seq],
       Hraw_J=[x['H'] for x in seq],initial_H_J=h0,cast_J=ledger,status=status,limits='|'.join(flags),log=tag+'/game.log')
def allkeys():
    for k in keyplan:
        for rep in range(1,4):
            tag=f'{k}r{rep}'
            if (R/tag/'run.json').exists():yield play(tag)
if __name__=='__main__':table(A/'RUNE-INPUT.csv',allkeys())
