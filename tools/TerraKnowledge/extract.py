from kb import *
# Match hints only. These tags never promote a research prototype to runtime.
RULES={
 'SPH':'WaterSph|SphCore|ShallowWater|TerraLiquid|SPH[-_. /]|SimLoad.WakeCoverage',
 'K5':'WakeCascade|SliceRouter|WakeCoverage|WaterSphCore|SimLoad.Wake|IslandWake|WakeEquivalence|TerraWorldFrameTests',
 'WMS':r'Wms|wms_|Persistence|Storage|TerraWorldFrame|WorldSave|ZoneDisk|PlayableLabDirector|TerraRestore',
 'FRAME':'TerraWorldFrame|WorldSave|TerraRestore|TerraSystemsSave|TerraSystemLinks',
 'ARS':r'ARS[./_-]|ArsSpatial|VisualResidency|LiveCollection|CellIndex','SAR':'SarShadow|SarSample|TerraVisualResidency',
 'SPHOBS':'SphObserv|TerraSystemLinks|WaterSphWorldTests','SIM':'SimLoad|GovIntentional|RunePhysicsWorld|TerraWakeCascade|WakeCoverage|TerraProfile',
 'UCT':'uct[._/]|ConservativeTransfer|CrossSystem|AMTransfer','AM':'/AM/|AMTransfer|MatterInteraction|CrossSystem',
 'SMS':'SMS|StructuralMatter|YardJoint|Fracture','VIS':'Niagara|Splash|Dust|Visual|MaterialLab|Presentation',
 'LOD':'LOD|AdaptiveTime|SimLoad|Residency','RUNES':'Rune|Casting','HEAT':'Therma|Heat|Temperature','FRACTURE':'Slice|Fracture|Shard',
 'ZONE':'ZoneState|ZoneDisk','ICE':'Ice|Freeze','CSR':'Csr|Neighbor','SIMD':'SIMD|VectorDistance','WGS':'Wgs|Genesis',
 'CRAFT':'Craft|Workshop','NPC':'/NPC/','CAT':'MaterialCatalog','F11':'CargoContact','FIELD':'Field','PLAYER':'Player|Playable'}
RX={k:re.compile(v,re.I) for k,v in RULES.items()}
def tags(n):return [k for k,v in RX.items() if v.search(n)]
def clean_id(s):return sha(s.encode())[:18]
TYPE=re.compile(r'^\s*(enum(?:\s+class)?|class|struct|interface)\s+(?:\w+_API\s+)?([A-Za-z_]\w*)\b')
FUNC=re.compile(r'^\s*(?:template\s*<[^>]+>\s*)?(?:[\w:<>*&~]+[ \t]+){0,8}((?:\w+::)*~?\w+)\s*\(([^;{}]{0,800})\)\s*(?:const\b\s*|override\b\s*|final\b\s*|noexcept\s*)*(?:[;{]|$)')
CONST=re.compile(r'\b(?:constexpr|constinit|static const)\s+[\w:<>]+\s+(\w+)\s*=')
CALL=re.compile(r'(?:::|\.|->)\s*([A-Za-z_]\w*)\s*\(')
TEST=re.compile(r'\b(Game\.[\w.]+)\b')
def symbols(c,sid,path,text,ss):
 lines=text.splitlines();scope=[];depth=0
 for n,x in enumerate(lines,1):
  x=x.split('//')[0][:1400];z=x.strip()
  if not z:continue
  if z.startswith('#include'):
   inc=re.search(r'"([^"]+)"',z)
   if inc:edge(c,sid,path,'DEPENDS_ON',inc[1],'confirmed',n)
   continue
  if 'Game.' in z and 'Test' in path:
   for name in TEST.findall(z):
    if name.count('.')>=2 and not name.endswith('.'):
     fact(c,sid,'testdef:'+name,'tests',name,{'actual':'NOT_RUN','definition':z,'environment':'UE','negative':None},set(tags(name)+ss),'test:'+str(n),n,trust='candidate')
     for s in tags(name):edge(c,sid,name,'TESTS',s,'inferred',n)
  match=TYPE.match(z);kind=None
  if match:kind,name=match.groups()
  elif (const:=CONST.search(z)):kind,name='constant',const[1]
  elif '(' in z and not z.startswith(('if','for','switch','return','while','else','#','case','UE_','check','ensure','IMPLEMENT_','UFUNCTION','UPROPERTY','TEST_')):
   fn=FUNC.match(z)
   if fn and (fn.start(1)>0 or '::' in fn[1] or z.endswith(('{',')'))) and not z.startswith(('static_cast','Cast<')):
    kind,name='function',fn[1]
  if kind:
   label=name.split('::')[-1]
   ident='sym:'+name+':'+clean_id(path+'|'+z.split('{')[0].strip())
   fact(c,sid,ident,'symbols',label,dict(name=name,signature=z[:640],category=kind,parser='lexical-v1'),ss,'line:'+str(n),n,trust='candidate')
   if kind=='function' and ('{' in z or (n<len(lines) and lines[n].strip().startswith('{'))):scope.append((name,depth))
  for m in CALL.finditer(z):
   if kind and m[1]==name.split('::')[-1]:continue
   edge(c,sid,scope[-1][0] if scope else path,'CALLS',m[1],'inferred',n)
  depth+=z.count('{')-z.count('}')
  if '}' in z:
   while scope and depth<=scope[-1][1]:scope.pop()
def process(c,sid,p,text,origin):
 ss=tags(p);low=p.lower();doc='doc:'+p
 proof='research' if p.startswith(('research/','local/')) else 'static'
 if p.startswith('local/raw/'):proof='raw-log'
 fact(c,sid,doc,'documents',p,{},ss,proof=proof,scope='historical' if origin=='local' else 'baseline')
 if (p.startswith('project/Source/') or p.startswith('research/terralab-convergence-implementation-2/SOURCE-CHANGES/') or p.startswith('research/terralab-convergence-engine-1/SOURCE-CHANGES/')) and low.endswith(('.cpp','.h','.hpp','.inl')):symbols(c,sid,p,text,ss)
 confirmed={'World/SimLoadGovernor.cpp':('FApp::GetIdleTime()','SIM','READS','FApp::GetIdleTime'),
 'World/TerraWorldFrame.cpp':('ZoneDisk::Replace(','FRAME','WRITES','ZoneDisk::Replace'),
 'World/TerraSystemLinks.cpp':('Water->SetSplashPressure(VisualPressure)','VIS','CONSUMES','visual pressure'),
 'Runes/WaterSphWorld.cpp':('StepSleep(Params.FixedDtS)','SPH','CALLS','StepSleep'),
 'Runes/SliceRouter.cpp':('Body->WakeAllRigidBodies()','K5','CALLS','WakeAllRigidBodies')}
 mark=confirmed.get(p.removeprefix('project/Source/Game/'))
 if mark and mark[0] in text:edge(c,sid,*mark[1:],'confirmed',text[:text.index(mark[0])].count('\n')+1)
 if p=='project/Source/Game/Runes/RuneEffects.cpp':
  for n,line in enumerate(text.splitlines(),1):
   case=re.search(r'case ERuneId::(\w+):\s*(Apply\w+)\(',line)
   if case:
    name,fn=case.groups()
    fact(c,sid,'dispatch:'+name,'contracts','Rune '+name+' → '+fn,dict(rule=line.strip(),authority='static dispatch; no runtime claim'),['RUNES',name],name,n,proof='static',trust='confirmed')
    edge(c,sid,'rune:'+name,'CALLS',fn,'confirmed',n)
 if p.endswith('git/history.jsonl'):
  for n,l in enumerate(text.splitlines(),1):
   r=json.loads(l);fact(c,sid,r['sha'],'commits',r['subject'],r,tags(r['subject']),str(n),n,proof='git',scope='historical')
 if p.endswith('git/branches.tsv'):
  for n,l in enumerate(text.splitlines(),1):
   rev,ref=l.split('\t',1);fact(c,sid,'ref:'+ref,'branches',ref,dict(commit=rev),tags(ref),ref,n,proof='git',scope='historical')
 if low.endswith(('.md','.txt','.rst')) and len(text)<500000 and not p.startswith(('research/terralab-convergence-implementation-2/','research/terralab-convergence-engine-1/')):
  for n,l in enumerate(text.splitlines(),1):
   l=l.strip()
   if not 20<=len(l)<=800:continue
   state=next((k for k,rx in [('rejected',r'отклонен|отклонён|rejected approach|не принято'),('obsolete',r'устаревш|superseded|obsolete'),('open',r'открытый вопрос|open question'),('proposal',r'предложени[ея]|proposed|proposal'),('conflicting',r'конфликт спецификаций|conflicting spec')] if re.search(rx,l,re.I)),None)
   if state:fact(c,sid,'decision:'+clean_id(p+l),'decisions',l[:128],dict(state=state,text=l),ss,'line:'+str(n),n,proof='proposal',trust='candidate',scope='historical')
   if re.search(r'инвариант|сохранени[ея] (массы|импульса|энергии)|\binvariant\b|\bconservation of\b',l,re.I):
    fact(c,sid,'candidate:'+clean_id(p+l),'contracts',l[:112],dict(rule=l,authority='unreviewed'),ss,'line:'+str(n),n,proof=proof,trust='candidate',scope='historical')
 if p.endswith('/TASK.md') and p.startswith('tasks/pending/'):
  key=p.split('/')[-2];fact(c,sid,key,'tasks',text[:120],{'goal':text,'criteria':p.replace('TASK.md','ACCEPTANCE.md'),'status':'historical queue'},tags(text[:900]),proof='proposal',trust='proposed')
 if p.startswith('research/') and ('test' in low or 'result' in low) and low.endswith(('.py','.cpp','.log','.csv','.json')):
  fact(c,sid,'fixture:'+clean_id(p),'tests',p.split('/')[-1],dict(actual='UNVERIFIED',environment='standalone',raw=p),ss,proof='standalone-model',trust='candidate',scope='historical')
 if p.endswith('/RUNE-INVENTORY.csv') and 'TERRALAB-R2-PHYSICS-RUNE-AUDIT-1/' in p and p.startswith('project/'):
  for n,r in enumerate(csv.DictReader(io.StringIO(text)),2):
   key='rune:'+r['name'];fact(c,sid,key,'runes',r['name'],r,['RUNES'],r['id'],n,proof='historical-audit',scope='historical')
   fact(c,sid,'contract:'+key,'contracts',r['display'],{k:r[k] for k in ['binding','activation','scalar_reference','candidate_effect','special','source']},['RUNES'],r['id'],n,proof='historical-audit',trust='historical',scope='historical')
 if p.startswith('local/') and p.endswith('/DEFECTS.csv'):
  for n,r in enumerate(csv.DictReader(io.StringIO(text)),2):
   if not r.get('id') or not (r.get('summary') or r.get('description')):continue
   name=r.get('system') or r.get('area') or ''
   fact(c,sid,'audit:'+clean_id(p)+':'+r['id'],'defects',r['id']+' '+name,r,tags(name+' '+str(r.get('location','')))+[name.split('/')[0]],r['id'],n,proof='historical-audit',trust='reported',scope='historical')
 if p.startswith('local/') and p.endswith('/EDGE-AUDIT.csv'):
  for n,r in enumerate(csv.DictReader(io.StringIO(text)),2):
   if not all(r.get(k) for k in ('edge_id','source','target')):continue
   fact(c,sid,'exchange:'+clean_id(p)+':'+r['edge_id'],'contracts',str(r.get('quantity')),r,[r['source'],r['target']],r['edge_id'],n,proof='research',trust='reported',scope='historical')
   edge(c,sid,r['source'],'PRODUCES',r['target'],'historical',n)
 if p.startswith('local/') and '/ADR/' in p and low.endswith('.md'):
  fact(c,sid,'adr:'+clean_id(p),'decisions',text.splitlines()[0][:130] if text else p,dict(state='research ADR',body=text[:6000]),tags(text[:1000]),proof='proposal',trust='reported',scope='historical')
 if p.startswith('local/') and p.endswith('MANIFEST.json') and 'suite_results' in text:
  try:data=json.loads(text)
  except ValueError:data={}
  if isinstance(data,dict) and isinstance(data.get('suite_results'),dict):
   for name,result in data['suite_results'].items():
    fact(c,sid,'model:'+clean_id(p+name),'tests',name,dict(actual=result,environment=data.get('evidence_level')),ss,name,proof='standalone-model',trust='reported',scope='historical')
 if p.startswith('TL-DS/WORK/logs/build-'):
  for n,line in enumerate(text.splitlines(),1):
   t=re.match(r'TEST (Success|Fail) (Game\.[\w.]+) errors=(\d+) warnings=(\d+)',line)
   if t:fact(c,sid,'old:'+clean_id(p+t[2]),'tests',t[2],dict(actual=t[1],errors=int(t[3]),warnings=int(t[4]),run=p),tags(t[2]),t[2],n,proof='ue-automation',trust='historical',scope='historical')
 if p=='TL-DS/REF/AUDIT/FINDINGS.csv':
  for n,r in enumerate(csv.DictReader(io.StringIO(text)),2):
   key=r['id'];fact(c,sid,'risk:'+key,'defects',key+' '+r['scope'],{**r,'severity':r['priority'],'status':'historical finding','fix_commit':None},[key]+tags(dump(r))+(['WMS','FRAME'] if key.startswith('S') else ['WMS','REGION'] if key.startswith('W') else ['UCT','AM'] if key in ['R04','Q2'] else []),key,n,proof='historical-audit',scope='historical')
 if p=='manifests/RESEARCH-INVENTORY.csv':
  for n,r in enumerate(csv.DictReader(io.StringIO(text)),2):
   fact(c,sid,'rd:'+r['package'],'branches',r['package'],r,tags(r['package']),r['package'],n,proof='git',scope='historical')
