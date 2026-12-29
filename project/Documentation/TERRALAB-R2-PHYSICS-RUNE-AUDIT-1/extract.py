"""Read the unmodified Development client's logs. No engine imports."""
from pathlib import Path
import csv,math,re,json,sys,hashlib,itertools,collections
R=Path('C:/Temp/TLRA-01')
A=Path(__file__).resolve().parent
G=Path('Game/Source/Game')
r=G/'Runes'
read=lambda p:p.read_text(encoding='utf-8-sig',errors='replace')
ids=re.findall(r'^\s*(\w+) UMETA\(DisplayName',read(r/'RuneTypes.h').split('};')[0],re.M)
plans=json.loads(read(R/'plan.json'))
mats=['Water','Copper','Biochar']
def need(x,k):
    if not x: raise ValueError(k)
def table(path,rows):
    it=iter(rows)
    first=next(it)
    with path.open('x',encoding='utf-8-sig',newline='') as f:
        w=csv.DictWriter(f,fieldnames=first,lineterminator='\n')
        w.writeheader()
        w.writerow(first)
        w.writerows(it)
def checked(tag):
    d=R/tag
    run=json.loads(read(d/'run.json'))
    need(run['exit']==0 and run['map'] and run['d3d'] and not run['fault'],tag)
    return read(d/'game.log')
def preview():
    ans={}
    for i in range(1,9):
        tag=f'P{i:02}'
        text=checked(tag)
        entries=re.findall(r'PreviewChain: Runes=\[([^\]]+)\] (.*)',text)
        need([s for s,v in entries]==[c[13:] for c in read(R/(tag+'.commands')).split(',')[:-1]],tag)
        for s,v in entries:
            values=[float(x) for x in re.findall(r'-?\d+\.\d+',v)]
            need(len(values)==16 and all(map(math.isfinite,values)) and s not in ans,s)
            ans[s]=(tag,v,values)
    need(len(ans)==2000,len(ans))
    return ans
coords={'Water':(-260,-260,18),'Copper':(-280,220,15),'Biochar':(270,-470,16)}
def actors(text):
    who={}
    data=collections.defaultdict(lambda:collections.defaultdict(list))
    for n,line in enumerate(text.splitlines(),1):
        m=re.search(r'\[\s*(\d+)\]\d+\) .*?PersistentLevel\.(Actor_\d+)\.(?:[^. ]+\.)?(\w+) = (.*)',line)
        if not m:continue
        frame,obj,k,v=m.groups()
        if k=='RelativeLocation':
            v=tuple(float(x) for x in re.findall(r'[XYZ]=(-?[\d.]+)',v))
            if not data[obj][k]:
                for mat,loc in coords.items():
                    if v==loc:who[mat]=obj
        data[obj][k].append((int(frame),v,n))
    return who,data
def number(x):
    v=float(x)
    need(math.isfinite(v),x)
    return v
def snapshot(a,j,mat):
    frame,p,ln=a['Profile'][j]
    props=dict(re.findall(r'(\w+)=([^,()]+)',p))
    need(props['MaterialName'].strip('"')==mat,mat)
    pick=lambda k:a[k][j][1]
    src=re.search(r'"Cast",\s*([-\d.]+)',pick('MagicInjectionJBySource'))
    loc=pick('RelativeLocation')
    need(len(loc)==3,loc)
    need(all(a[k][j][0]==frame for k in ('MassKg','RelativeLocation','CustomTimeDilation','bHidden','ActiveResistance','GravityTimeRemaining','MagicInjectionJBySource','StoredCharge')),ln)
    return dict(K=number(props['Temperature_K']),phase=props['Phase'],solid=number(props['SolidFraction']),Eraw_J=number(props['InternalEnergy_J']),cast_J=number(src[1]) if src else 0.,mass_kg=number(pick('MassKg')),charge=number(pick('StoredCharge')),resist=number(pick('ActiveResistance')),gravity_s=number(pick('GravityTimeRemaining')),timeScale=number(pick('CustomTimeDilation')),hidden=pick('bHidden'),xyz_cm=loc,frame=frame,line=ln)
def diff(a,b):
    keys={'K':.01,'phase':0,'solid':.00001,'cast_J':.1,'mass_kg':1e-5,'charge':.00001,'resist':.00001,'gravity_s':.00001,'timeScale':.00001,'hidden':0}
    out=[k for k,e in keys.items() if (a[k]!=b[k] if not e else abs(a[k]-b[k])>e)]
    if math.dist(a['xyz_cm'],b['xyz_cm'])>1.:out.append('xyz_cm')
    return out
def one(tag):
    seq=plans[tag[:-2]]
    text=checked(tag)
    who,data=actors(text)
    dispatch=re.findall(r'CastRune: chain \[(.*?)\] -> (\w+)',text)
    expected=[(c,who.get(m)) for c in seq if c!='NOTARGET' for m in mats]
    if seq==['NOTARGET']:need('no actor with material' in text,tag)
    ok=dispatch==expected
    for m in mats:
        obj=who.get(m)
        row=dict(id=tag,material=m,target=obj,chain=' -> '.join(seq) or 'idle',mode={'S':'single','Z':'control','B':'one_cast','Q':'two_calls_frame0','T':'long'}[tag[0]],dispatch=ok,status='UNKNOWN',reason='',effect='',d3_cm='',mid_K='',log=tag+'/game.log')
        for prefix in ('before','immediate','step3'):
            for k in ('K phase solid Eraw_J cast_J mass_kg charge resist gravity_s timeScale hidden xyz_cm frame line').split():
                row[prefix+'_'+k]=''
        st=[]
        try:
            need(obj and ok,'dispatch '+str(dispatch))
            a=data[obj]
            need(len(a['Profile'])==3+int(len(seq)==2),'profile count')
            if len(seq)==2:
                row['mid_K']=number(re.search(r'Temperature_K=([^,]+)',a['Profile'][1][1])[1])
            st=[snapshot(a,j,m) for j in (0,-2,-1)]
            need([x['frame'] for x in st]==[0,0,3],'frame')
            for pref,state in zip(('before','immediate','step3'),st):
                for k,v in state.items():row[pref+'_'+k]=v
        except (ValueError,KeyError,IndexError,TypeError) as err:
            row['reason']=str(err)
            st=[]
        yield m,row,st
def samples(rounds=3,partial=False):
    for rep in range(1,rounds+1):
        baseline={}
        for code in plans:
            tag=f'{code}r{rep}'
            if partial and not (R/tag/'run.json').exists():continue
            for m,row,st in one(tag):
                if st:
                    if code=='Z00':baseline[m]=st
                    ref=baseline[m]
                    need(not diff(st[0],ref[0]),tag+' initial')
                    direct=diff(st[1],ref[1])
                    shift=math.dist(st[2]['xyz_cm'],ref[2]['xyz_cm'])
                    row['effect']='|'.join(direct)
                    row['d3_cm']=round(shift,5)
                    row['status']='PASS_RUNTIME' if direct else 'PARTIAL'
                    if not direct:row['reason']='no immediate delta in measured fields'
                    if code[0]=='Z':
                        row['status']='PASS_RUNTIME' if not direct and shift<=1 else 'FAIL'
                        row['reason']='negative control'
                yield row
if __name__=='__main__':
    table(A/'RUNE-RUNTIME-EXPERIMENTS.csv',samples())
