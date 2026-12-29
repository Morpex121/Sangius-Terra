from player import *
def rules():
    text=read(r/'RuneMatrix.cpp')
    block=text.split('void URuneMatrix::ApplyPairInteraction')[1].split('void URuneMatrix::ApplyTriple')[0]
    a={}
    for m in re.finditer(r'if \((.*?)\n\s*\{(.*?)return;',block,re.S):
        for x,y in re.findall(r'A == ERuneId::(\w+) && B == ERuneId::(\w+)',m[1]):
            need((x,y) not in a,'duplicate rule')
            a[x,y]=m[2].strip().replace('\t','').replace('\n',' ')
    for line in block.splitlines():
        if line.startswith('\tcase ERuneId::'):x=line.split('::')[1].split(':')[0]
        if line.startswith('\t\tcase ERuneId::'):y=line.split('::')[1].split(':')[0]
        if line.startswith('\t\t\tS.'):a[x,y]=(a.get((x,y),'')+' '+line.strip()).strip()
    return a
P=preview()
special=rules()
default=[293.15,0.,0.,0.,0.,0.,.5,.5,.5,0.,0.,0.,1.,-9.81,0.,0.]
labels='T shock light Vx Vy Vz entropy life death charge memory void time gravityZ space resistance'.split()
def changed(values,ref):
    return '|'.join(k for k,x,y in zip(labels,values,ref) if abs(x-y)>.00001)
def label(n):return f'{ids.index(n):02}'
def slug(name):return str(slots.index(name)) if name in slots else ''
def keyid(a,b):return 'Kp'+slug(a)+slug(b) if a in slots and b in slots else ''
def load():
    grouped=collections.defaultdict(list)
    for row in samples():grouped[row['id'][:-2],row['material']].append(row)
    keys=collections.defaultdict(list)
    for row in allkeys():keys[row['id'][:-2]].append(row)
    return grouped,keys
def pairs(g,k):
    for a,b in itertools.product(ids,repeat=2):
        ab=a+' '+b
        ba=b+' '+a
        source,vec,values=P[ab]
        code=label(a)+label(b)
        click=keyid(a,b)
        direct='B'+code
        seen=k.get(click,[])
        direct_rows=[row for m in mats for row in g.get((direct,m),[])]
        added=[x+y-z for x,y,z in zip(P[a][2],P[b][2],default)]
        yield dict(A=a,B=b,id_A=ids.index(a),id_B=ids.index(b),preview='PASS_RUNTIME',scope='debug / PreviewChain / Stone / magnitude 1 / no actor',
          vector=vec,reverse=P[ba][1],order_diff=changed(values,P[ba][2]) or 'same printed',
          residual_vs_sum='random' if 'Perthro' in (a,b) else changed(values,added) or 'same printed',
          random_memory='Perthro' in (a,b),rule=special.get((a,b),'no explicit pair branch'),
          actor_case=direct if direct_rows else 'NOT_RUN',actor_dispatch=sum(x['dispatch'] for x in direct_rows),
          actor_immediate_changes=sum(bool(x['effect']) for x in direct_rows),
          sequence='Q'+code if direct_rows else 'NOT_RUN',player_keys=click if seen else 'NOT_RUN',
          input_reached=sum(bool(x['hits']) and 'NOT_REACHED' not in x['limits'] for x in seen),
          input_T_K=[x['T_K'] for x in seen] or 'NOT_RUN',input_phases=[x['phase'] for x in seen] or 'NOT_RUN',
          input_status=[x['status'] for x in seen] or 'NOT_RUN',input_separate=('Ks'+click[2:]) if seen else 'NOT_RUN',
          log=source+'/game.log',reverse_log=P[ba][0]+'/game.log')
def inventory(g,k):
    names=dict(re.findall(r'(\w+) UMETA\(DisplayName = "([^"]+)"',read(r/'RuneTypes.h')))
    rows=list(csv.DictReader(read(Path('Game/docs/data/runes.csv')).splitlines()))
    need([x['rune_id'] for x in rows]==ids,'order')
    channels=dict(temperature='ΔK via H(T), kg, cp and phase',light_flux='preview light, no direct package transfer',
        entropy='positive entropy triggers chaos impulse on simulating body',velocity='m/s oriented, max 30; requires movable sim target',
        life_force='heal or nature timer, needs health for healing',memory='echo value, not observed by GetAll',
        gravity_z='-Z m/s², status needs sim body',resistance='temporary scalar, cap 0.8',time_rate='actor CustomTimeDilation, no solver clock proof',
        space_distortion='swept actor move cm',void='matrix Void differs from caster price',charge='stored game units, not measured C',
        death_force='damage requires Health',random_shift='random memory factor',normal_target='normalization target')
    for i,rec in enumerate(rows):
        name=rec.pop('rune_id')
        effects={x:v for x,v in rec.items() if float(v)!=0}
        code='S'+label(name)
        extra=''
        if name in ('Chaos','Cosmos','TheOne'):extra='cosmic trigger in ApplyCast'
        if name=='Claw':extra='Q lead routes to cut on registered actor, not equivalent to direct CastRune'
        if name=='Balance':extra='approaches target, neutral on default'
        key='Ku'+slug(name)
        inputs=k.get(key,[])
        row=dict(id=i,name=name,display=names[name],binding=slug(name) or 'picker source only',activation='slot + Q' if slug(name) else 'Tab / assign slot / Q not individually verified',
           scalar_reference=json.dumps(effects,ensure_ascii=False),candidate_effect=' | '.join(channels[x] for x in effects),special=extra,
           preview=P[name][1],printed_changes=changed(P[name][2],default) or 'none',actor_test=code,
           input_actor_K=[x['T_K'] for x in inputs] or 'NOT_RUN',input_result=[x['status'] for x in inputs] or 'NOT_RUN',
           visuals='screenshots I1WaterInput' if name in ['Isa','Fehu'] else 'UNKNOWN',
           source='Runes/RuneEffects.cpp:345; RuneMatrix.cpp:29; RuneEffectSolver.cpp:71; RunePhysicsComponent.cpp:124',
           log=P[name][0]+'/game.log')
        for m in mats:
            values=g.get((code,m),[])
            row[m]='; '.join(x['status']+' '+(x['effect'] or x['reason']) for x in values) or 'NOT_RUN'
        yield row
if __name__=='__main__':
    g,k=load()
    table(A/'RUNE-PAIR-MATRIX.csv',pairs(g,k))
    table(A/'RUNE-INVENTORY.csv',inventory(g,k))
    table(A/'PREVIEW.csv',(dict(name=n,id=p,vector=v) for n,(p,v,_) in P.items()))
