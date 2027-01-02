from extract import *
def register(c,sid,p,text):
 if p=='manifests/INTEGRATION-STATUS.json':
  for k,r in json.loads(text)['systems'].items():
   if r['kind']!='runtime':
    fact(c,sid,'branch:'+k,'branches',k,r,tags(k),k,proof='historical-audit',scope='historical');continue
   path=(r.get('production_path') or '').replace('Game/Source/','project/Source/')
   ss=[k];links=refs(c,[path])
   info={**r,'name':k,'level':r['kind'],'state_authority':{'FRAME':'FTerraWorldFrame','WMS':'world frame plus durable storage','SIM':'USimLoadGovernorSubsystem','ARS':'visual residency only','SPH':'WaterSph::FCore','SPHOBS':'read only','VIS':'presentation only','SAR':'shadow telemetry only'}.get(k,'unresolved'),'inputs':r['dependencies'],'outputs':r['connection'],'files':[path] if path else [],'integration':r['status'],'limitations':r['blockers']}
   fact(c,sid,k,'systems',k+' '+str(r['purpose']),info,ss,k,proof='registry',trust='declared',refs=links)
   fact(c,sid,'contract:'+k,'contracts','Contract '+k,dict(r['math_contract'] or {},authority='engineering registry',mode=r['mode'],criterion=r['minimum_criterion']),ss,k,proof='registry',trust='declared',refs=links)
   if path:edge(c,sid,path,'IMPLEMENTS',k,'declared')
   for dep in r['dependencies']:edge(c,sid,k,'DEPENDS_ON',dep,'declared')
 if p=='manifests/SYSTEMS.json':
  for r in json.loads(text)['systems']:
   fact(c,sid,'atlas:'+r['id'],'contracts',r['title'],r,['ATLAS-'+r['id']]+tags(r['title']),r['id'],proof='historical-audit',trust='historical',scope='historical')
 if p=='manifests/CONTROL.json':
  v=json.loads(text)
  if v.get('production_commit')!=get(c,'baseline'):raise ValueError('control baseline mismatch')
  run=v['automation_run'];log='Tests-'+run[4:]+'.log'
  keys=['K5','SIM','ARS','SPH','SPHOBS']
  fact(c,sid,'build:'+run,'builds',v['build'],dict(run=run,source=v['raw']['build-'+run[4:]+'.log'],basis=v['revision_basis']),keys,'build',proof='ue-build',trust='verified')
  for name,r in v['automation'].items():
   systems=tags(name)
   if name.endswith('WakeCoverageK5'):systems+=['SIM','SPH','K5']
   paths=[x[0] for x in c.execute("SELECT path FROM tests WHERE id=?",('testdef:'+name,))]
   fact(c,sid,'test:'+name,'tests',name,dict(**r,actual=r['status'],expected='PASS',environment='UE Editor Win64',run=run,raw_log=log,raw_sha256=v['raw'][log]['sha256'],negative='negative=1' if name.endswith('WakeCoverageK5') else None,command='Automation RunTests '+name,definitions=paths),systems,name,proof='ue-automation',trust='verified',refs=refs(c,paths))
   for key in set(systems):edge(c,sid,name,'TESTS',key,'inferred')
  fact(c,sid,'K5:counts','measurements','K5 '+v['K5'],dict(result=v['K5'],test='Game.SimLoad.WakeCoverageK5',log=log,sha256=v['raw'][log]['sha256']),['K5','SIM','SPH'],'K5',proof='ue-automation',trust='verified',refs=refs(c,['project/Source/Game/World/TerraWakeCascade.h','project/Source/Game/Runes/WaterSphCore.cpp']))
  for tag,r in v['world'].items():
   ss=['ARS','SIM','WMS','FRAME','SPH','VIS']
   r.update(raw_sha256=v['raw'][r['log']]['sha256'],comparison='One run per setting. Different pacing. Not a causal benchmark.',frames=720)
   for cat,proof in [('performance','gpu-benchmark'),('tests','ue-runtime')]:
    raw=refs(c,[r['profile']]);assert raw[r['profile']]!='MISSING'
    fact(c,sid,cat+':run-'+tag,cat,r['test']+' '+tag,r,ss,'world/'+tag,proof=proof,trust='verified',refs=raw)
 if p=='knowledge/curated.json':
  v=json.loads(text)
  for r in v['items']:
   fact(c,sid,r['id'],r['kind'],r['title'],r['data'],r['systems'],r['id'],proof=r['proof'],trust=r['trust'],refs=refs(c,r.get('files',[])))
  for a,rel,b,conf in v['edges']:edge(c,sid,a,rel,b,conf)
 if p=='knowledge/history.jsonl':
  for i,l in enumerate(text.splitlines(),1):
   r=json.loads(l);fact(c,sid,r['sha'],'commits',r['subject'],r,tags(r['subject']),str(i),i,proof='git',scope='historical')
 if p in ('knowledge/imp2-import.json','knowledge/ce1-import.json','knowledge/kb3-curation.json'):
  v=json.loads(text)
  for r in v['facts']:
   line=max(1,int(r.get('line') or 1))
   fact(c,sid,r['id'],r['kind'],r['title'],r['data'],r.get('systems',[]),r.get('section',r['id']),line,
        int(r.get('last') or line),proof=r.get('proof','research'),trust=r.get('trust','reported'),
        scope=r.get('scope','historical'),refs=refs(c,r.get('files',[])))
  for e in v.get('edges',[]):
   if isinstance(e,dict):
    a,rel,b,conf=e['source'],e['rel'],e['target'],e.get('confidence','declared')
   else:
    a,rel,b,conf=e
   edge(c,sid,a,rel,b,conf)
  for x in v.get('conflicts',[]):
   # conflict endpoints can be stored as fact ids in the same import source
   l=c.execute('SELECT fid FROM facts WHERE id=? AND sid=?',(x['left'],sid)).fetchone()
   r=c.execute('SELECT fid FROM facts WHERE id=? AND sid=?',(x['right'],sid)).fetchone()
   if l and r:
    c.execute('INSERT OR REPLACE INTO conflicts(id,subject,left_fid,right_fid,status) VALUES(?,?,?,?,?)',
              (x['id'],x['subject'],l[0],r[0],x.get('status','open')))
