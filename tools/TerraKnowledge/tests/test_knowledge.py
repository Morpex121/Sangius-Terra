import tempfile,unittest,sys,subprocess,shutil
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from build_index import run
from build_context import context,pack
from query import find
from ingest_package import ingest,zipfile
from kb import *
from validate import validate
from export import export
from benchmark import measure
class Acceptance(unittest.TestCase):
 def setUp(self):
  tmp=tempfile.TemporaryDirectory();self.addCleanup(tmp.cleanup)
  self.p=Path(tmp.name);self.root=self.p/'input';self.db=self.p/'k.sqlite'
  self.rev='1'*40
  self.src=self.root/'project/Source/Game/Runes/WaterSphCore.cpp'
  self.src.parent.mkdir(parents=True)
  self.src.write_text('void FCore::ApplyFieldDelta(float d)\n{\n Body.Wake(d);\n}\n// thermal conductivity\n')
  folder=self.root/'knowledge';folder.mkdir()
  (folder/'curated.json').write_text(dump(dict(items=[dict(id=k,kind=cat,systems=['SPH'],title=k,data=dict(note='mass invariants'),files=['project/Source/Game/Runes/WaterSphCore.cpp'],proof='static',trust='verified') for k,cat in [('SPH','systems'),('mass','contracts')]],edges=[['SPH','DEPENDS_ON','AM','declared']])))
  self.out=self.p/'agent.zip';self.update()
  self.c=connect(self.db,True);self.addCleanup(self.c.close)
 def update(self):return run(self.root,self.db,revision=self.rev)
 def count(self,t):return self.c.execute('select count(*) from '+t).fetchone()[0]
 def delta(self,i=0,rev=None):
  p=self.p/(str(i)+'.zip');b=('result '+str(i)).encode()
  d=dict(schema=1,agent='agent-'+str(i),baseline=rev or self.rev,items=[dict(id='result-x',kind='claims',systems=['SPH'],data={'value':i},provenance=dict(path='report.md',sha256=sha(b),section='table'))])
  pack({'delta.json':dump(d).encode(),'report.md':b,'run.py':b'raise SystemExit(7)'},p);return p
 def test_01_fresh(self):
  self.assertEqual(validate(self.c)['counts']['symbols'],1)
 def test_02_repeat(self):
  n=self.count('changes');self.assertEqual(self.update()['unchanged'],2);self.assertEqual(n,self.count('changes'))
 def test_03_incremental(self):
  (self.root/'note.md').write_text('water');r=self.update();self.assertEqual((r['added'],r['unchanged']),(1,2))
 def test_04_idempotent(self):
  p=self.delta();ingest(self.c,p);self.assertTrue(ingest(self.c,p)['duplicate']);self.assertEqual(self.count('packages'),1)
 def test_05_conflict(self):
  ingest(self.c,self.delta());self.assertEqual(ingest(self.c,self.delta(1))['conflicts'],1)
  self.assertEqual(self.count('tasks'),1);self.assertEqual(len(find(self.c,kind='claims')),2)
 def test_06_removed(self):
  self.src.unlink();self.assertEqual(self.update()['removed'],1);self.assertFalse(find(self.c,symbol='ApplyFieldDelta'))
  self.assertFalse(find(self.c,text='thermal conductivity'));self.assertGreater(validate(self.c)['stale'],0)
 def test_07_changed(self):
  orig=self.src.read_bytes();self.src.write_text('struct B {};');self.update()
  self.assertEqual(self.count('sources'),3);self.assertFalse(find(self.c,symbol='ApplyFieldDelta'))
  self.src.write_bytes(orig);self.update();self.assertEqual(self.count('sources'),3);self.assertEqual(len(find(self.c,symbol='ApplyFieldDelta')),1)
 def test_08_wrong_revision(self):
  self.assertTrue(ingest(self.c,self.delta(rev='2'*40))['stale'])
  self.assertFalse(find(self.c,kind='claims'));self.assertEqual(find(self.c,kind='claims',include_stale=True)[0]['validity'],'stale-revision')
 def test_09_query(self):
  self.assertEqual(find(self.c,symbol='ApplyFieldDelta',system='SPH')[0]['line'],1)
  self.assertTrue(find(self.c,text='thermal conductivity'))
 def test_10_edges(self):
  self.assertIn('AM',dependencies(self.c,['SPH']));self.assertEqual(find(self.c,symbol='Wake',dependencies=True)[0]['confidence'],'inferred')
 def test_11_budget(self):
  r=context(self.c,self.out,system='SPH',budget_kib=32)
  with zipfile.ZipFile(self.out) as z:
   self.assertEqual(sum(m.file_size for m in z.infolist()),r['bytes']);self.assertLessEqual(r['bytes'],32768)
   self.assertIn(b'mass invariants',z.read('knowledge.jsonl'))
   for line in z.read('SHA256SUMS').decode().splitlines():
    h,p=line.split('  ',1);self.assertEqual(sha(z.read(p)),h)
 def test_12_tiny(self):
  with self.assertRaisesRegex(ValueError,'Mandatory'):context(self.c,self.out,system='SPH',budget_kib=1)
  self.assertFalse(self.out.exists())
 def test_13_archive_defenses(self):
  self.out.write_bytes(b'broken')
  with self.assertRaises(ValueError):ingest(self.c,self.out)
  for n,b in [('../oops',b'no'),('D:/x',b'x'),('huge.txt',b'x'*200000),('a\\b',b'x'),('nul.txt',b'x')]:
   with zipfile.ZipFile(self.out,'w',8) as z:z.writestr(n,b)
   if n=='a\\b':self.out.write_bytes(self.out.read_bytes().replace(b'a/b',b'a\\b'))
   with self.assertRaises(ValueError):ingest(self.c,self.out)
  self.assertEqual(self.count('packages'),0)
 def test_14_provenance(self):
  ingest(self.c,self.delta());r=find(self.c,kind='claims')[0]
  self.assertEqual(r['sha'],sha(b'result 0'));self.assertEqual(r['validity'],'unverified')
  with self.c:self.c.execute("UPDATE blobs SET bytes=0")
  with self.assertRaises(ValueError):validate(self.c)
 def test_15_five_agents(self):
  for i in range(5):ingest(self.c,self.delta(i))
  self.assertEqual(self.count('packages'),5);self.assertEqual(self.count('conflicts'),10);self.assertEqual(self.count('tasks'),10)
 def test_16_snapshot(self):
  out=self.p/'export';export(self.c,out,True);c=connect(out/'snapshot.sqlite')
  self.assertEqual(validate(c),validate(self.c));c.close()
  self.assertEqual(len(read(out/'evidence.jsonl').splitlines()),self.count('facts'))
 def test_17_interrupted(self):
  p=self.delta();count=self.count('sources')
  def interrupt():raise KeyboardInterrupt
  with self.assertRaises(KeyboardInterrupt):ingest(self.c,p,interrupt)
  self.assertEqual(count,self.count('sources'));self.assertEqual(ingest(self.c,p)['items'],1)
 def test_18_rss(self):
  self.assertGreater(measure([HOME/'query.py','--db',self.db,'--system','SPH'])['peak_rss_bytes'],0)
 def test_19_latency(self):
  self.assertGreater(measure([HOME/'query.py','--db',self.db,'--symbol','ApplyFieldDelta'])['seconds'],0)
 def test_20_reproducible(self):
  context(self.c,self.out,system='SPH');b=self.out.read_bytes();self.update();context(self.c,self.out,system='SPH');self.assertEqual(b,self.out.read_bytes())
 def test_21_real_return(self):
  context(self.c,self.out,system='SPH')
  with zipfile.ZipFile(self.out) as z:
   for n in ('return_delta.py','MANIFEST.json','notes.md','items.json'):(self.p/n).write_bytes(z.read(n))
  subprocess.run([sys.executable,'return_delta.py','worker'],cwd=self.p,check=True)
  self.assertEqual(ingest(self.c,self.p/'knowledge-delta.zip')['items'],1)
 def test_22_migration(self):
  with self.c:self.c.executescript('drop table conflicts;pragma user_version=1;')
  c=connect(self.db,True);self.assertEqual(validate(c)['schema'],2);c.close()
 def test_23_failed_update(self):
  self.src.write_text('struct Changed {};');(self.root/'knowledge/curated.json').write_text('[')
  with self.assertRaises(ValueError):self.update()
  self.assertTrue(find(self.c,symbol='ApplyFieldDelta'))
 def test_24_missing_reference(self):
  self.src.unlink();self.update()
  with self.assertRaises(ValueError):context(self.c,self.out,system='SPH')
 def test_25_utf16(self):
  p=self.root/'report.log';p.write_text('теплопроводность',encoding='utf-16');self.update()
  self.assertTrue(find(self.c,text='теплопроводность'))
  r=self.c.execute("SELECT sha FROM sources WHERE path='report.log'").fetchone()
  self.assertEqual(r[0],sha(p.read_bytes()))
 def _add_task(self,task_id,required,extra_items=()):
  cur=json.loads((self.root/'knowledge/curated.json').read_text(encoding='utf-8'))
  cur['items'].append(dict(id=task_id,kind='tasks',title='split stress',systems=['SPH'],data=dict(goal='Check mandatory budget packaging',acceptance='All linked parts stay within budget',required=list(required),defects=[],knowledge=['SPH'],depends_on=[],status='proposed',environment='Python 3 + SQLite, no UE/GPU',test='test.sph',return_files=[]),proof='static',trust='verified',files=list(required)))
  cur['items'].extend(extra_items);(self.root/'knowledge/curated.json').write_text(dump(cur))
 def _split_files(self):
  paths=[]
  for name,size in [('Big.cpp',120000),('Mid.cpp',16000),('Small.cpp',14000)]:
   p=self.root/'project/Source/Game/Runes'/name
   p.write_text(('// '+name+' invariant\n')*(size//20+1))
   paths.append('project/Source/Game/Runes/'+name)
  self._add_task('TASK-SPLIT',paths);self.update();return paths
 def test_26_profiles_required(self):
  from build_context import profile_for,load_profiles
  p=load_profiles();self.assertEqual(set(p),{'MICRO','SMALL','STANDARD','EXTENDED','CUSTOM'})
  for name,kib in [('MICRO',32),('SMALL',128),('STANDARD',512),('EXTENDED',1024)]:
   self.assertEqual(profile_for(name,None)[1]['kib'],kib)
  for alias,target in [('haiku','STANDARD'),('haiku-standard','STANDARD'),('HAIKU-MICRO','MICRO'),('deepseek-integration','EXTENDED')]:
   self.assertEqual(profile_for(alias,None)[0],target)
  with self.assertRaises(ValueError):profile_for('CUSTOM',None)
  self.assertEqual(profile_for('CUSTOM',budget_kib=64)[1]['kib'],64)
  with self.assertRaises(ValueError):profile_for('nope',None)
 def test_27_linked_split_micro(self):
  paths=self._split_files()
  r=context(self.c,self.out,task='TASK-SPLIT',target='MICRO')
  self.assertEqual(r['profile'],'MICRO');self.assertEqual(r['budget_bytes'],32*1024)
  self.assertTrue(r['split']);self.assertGreater(r['total_parts'],1)
  self.assertTrue((self.p/(self.out.stem+'.part2'+self.out.suffix)).is_file())
  parts=[]
  for i in range(1,r['total_parts']+1):
   p=self.out if i==1 else self.p/(self.out.stem+'.part%d'%i+self.out.suffix)
   with zipfile.ZipFile(p) as z:
    files={n:z.read(n) for n in z.namelist()}
    self.assertLessEqual(sum(len(b) for b in files.values()),32*1024)
    m=json.loads(files['MANIFEST.json']);self.assertEqual((m['part'],m['parts']),(i,r['total_parts']))
    link=json.loads(files['LINKAGE.json']);self.assertEqual(link['parts'],r['total_parts'])
    self.assertEqual(len(link['siblings']),r['total_parts']-1)
    for sib in link['siblings']:self.assertTrue((self.p/sib).is_file())
    for line in files['SHA256SUMS'].decode().splitlines():
     h,n=line.split('  ',1);self.assertEqual(sha(files[n]),h)
   parts.append(files)
  # every mandatory selected record must appear exactly once across linked parts
  ids=[]
  for f in parts:
   for line in f['knowledge.jsonl'].decode().splitlines():ids.append(json.loads(line)['id'])
  self.assertEqual(len(ids),len(set(ids)));self.assertGreater(len(ids),0)
  self.assertIn('TASK-SPLIT',ids)
  self.assertIn('mass',ids)
  self.assertIn('SPH',ids)
  self.assertEqual(sum(json.loads(f['MANIFEST.json'])['records_here']['records']+json.loads(f['MANIFEST.json'])['records_here']['research']+json.loads(f['MANIFEST.json'])['records_here']['forbidden'] for f in parts),len(ids))
  included={i for f in parts for i in json.loads(f['MANIFEST.json'])['included_record_ids']}
  self.assertEqual(included,set(ids))
  # relevant_sources category is populated on final result and per part
  self.assertGreater(r['categories']['relevant_sources'],0)
  seen_paths=set()
  for f in parts:
   cats=json.loads(f['categories.json']);self.assertIn('relevant_sources',cats['categories']);self.assertIsInstance(cats['excluded'],dict)
   seen_paths.update(cats['included_sources'])
  for req in paths:
   self.assertIn(req,seen_paths)
 def test_28_context_chunk_reassembly(self):
  paths=self._split_files();r=context(self.c,self.out,task='TASK-SPLIT',target='MICRO')
  chunks={};full=[];files_by_part={}
  for i in range(1,r['total_parts']+1):
   p=self.out if i==1 else self.p/(self.out.stem+'.part%d'%i+self.out.suffix)
   with zipfile.ZipFile(p) as z:
    f={n:z.read(n) for n in z.namelist()}
   m=json.loads(f['MANIFEST.json']);full.append(m);files_by_part[i]=f
   for c in m['chunked_sources']:
    entry=chunks.setdefault((c['path'],c['sha256']),[])
    entry.append((c['offset'],c['length'],c['name'],f[c['name']]))
  self.assertGreater(len(chunks),0)
  for (path,h),info in chunks.items():
   data=b''.join(b for _,_,_,b in sorted(info))
   self.assertEqual(sha(data),h)
   self.assertEqual(len(data),sum(x[1] for x in info))
   self.assertEqual(data,(self.root/path).read_bytes())
  # every required source is fully present either as complete file or as reassembled chunks
  for req in paths:
   found=False
   for i,f in files_by_part.items():
    if req in f:
     self.assertEqual(f[req],(self.root/req).read_bytes());found=True
   for (path,h),info in chunks.items():
    if path==req:
     data=b''.join(b for _,_,_,b in sorted(info));self.assertEqual(sha(data),h);found=True
   self.assertTrue(found,req)
 def test_29_sensitive_rejected_and_no_partial_output(self):
  bad=self.root/'project/Source/Game/Runes/Leak.cpp';bad.write_text('// token ghp_'+'a'*36+'\n')
  self._add_task('TASK-LEAK',['project/Source/Game/Runes/Leak.cpp']);self.update();out=self.p/'leak.zip'
  with self.assertRaisesRegex(ValueError,'sensitive'):context(self.c,out,task='TASK-LEAK')
  self.assertFalse(out.exists());self.assertFalse(list(self.p.glob('leak*.zip')))
  bad.unlink();self.update()
 def test_30_three_agents_parallel(self):
  # three independent delta packages built from one baseline, ingested sequentially
  ps=[]
  for i in range(3):
   p=self.p/('a%d.zip'%i);b=('agent '+str(i)).encode()
   d=dict(schema=1,agent='parallel-'+str(i),baseline=self.rev,items=[
    dict(id='shared-topic',kind='claims',systems=['SPH'],data={'value':i},provenance=dict(path='n.md',sha256=sha(b),section='s')),
    dict(id='unique-'+str(i),kind='results',systems=['SPH'],data={'v':i},provenance=dict(path='n.md',sha256=sha(b),section='s'))])
   pack({'delta.json':dump(d).encode(),'n.md':b},p);ps.append(p)
  res=[ingest(self.c,p) for p in ps]
  self.assertEqual([x['conflicts'] for x in res],[0,1,2])
  self.assertEqual(self.count('packages'),3);self.assertEqual(self.count('conflicts'),3)
  self.assertTrue(ingest(self.c,ps[1])['duplicate'])
  self.assertTrue(ingest(self.c,ps[0])['duplicate'])
  self.assertEqual(self.count('conflicts'),3);self.assertEqual(find(self.c,kind='results',include_stale=True).__len__(),3)
 def test_31_rename_stale_evidence_recovery(self):
  note=self.root/'note.md';note.write_text('rename probe evidence\n')
  cur=json.loads((self.root/'knowledge/curated.json').read_text(encoding='utf-8'))
  cur['items'].append(dict(id='rename-probe',kind='contracts',systems=['SPH'],title='rename probe',data={'note':'rename probe evidence'},files=['note.md'],proof='static',trust='verified'))
  (self.root/'knowledge/curated.json').write_text(dump(cur))
  self.update()
  r=self.c.execute("SELECT id,validity FROM evidence WHERE id='rename-probe' AND kind='contracts'").fetchone()
  self.assertEqual((r['id'],r['validity']),('rename-probe','verified'))
  moved=self.root/'moved.md';note.rename(moved)
  res=self.update();self.assertEqual(res['removed'],1);self.assertGreaterEqual(res['added'],1)
  active=self.c.execute("SELECT path FROM sources WHERE active=1 AND origin='mirror'").fetchall()
  paths={x['path'] for x in active}
  self.assertIn('moved.md',paths);self.assertNotIn('note.md',paths)
  stale=self.c.execute("SELECT validity FROM evidence WHERE id='rename-probe'").fetchone()['validity']
  self.assertEqual(stale,'stale-source')
  self.assertEqual(len(find(self.c,kind='contracts')),1)  # only original 'mass'
  hidden=find(self.c,kind='contracts',include_stale=True)
  self.assertTrue(any(x['id']=='rename-probe' and x['validity']=='stale-source' for x in hidden))
  self.assertGreater(validate(self.c)['stale'],0)
  moved.rename(note);self.update()
  restored=self.c.execute("SELECT validity FROM evidence WHERE id='rename-probe'").fetchone()['validity']
  self.assertEqual(restored,'verified')
  self.assertEqual(find(self.c,kind='contracts').__len__(),2)
 def test_32_baseline_change(self):
  before=self.count('sources');old_rev=self.c.execute("SELECT rev FROM sources WHERE active=1 AND path='project/Source/Game/Runes/WaterSphCore.cpp'").fetchone()['rev']
  self.assertEqual(old_rev,self.rev)
  self.rev='2'*40;res=self.update()
  self.assertEqual(validate(self.c)['baseline'],self.rev)
  self.assertGreater(res.get('changed',0),0);self.assertEqual(res.get('unchanged',0),0)
  self.assertGreater(self.count('sources'),before)
  active_revs={x[0] for x in self.c.execute("SELECT DISTINCT rev FROM sources WHERE active=1")}
  self.assertEqual(active_revs,{self.rev})
  superseded=find(self.c,symbol='ApplyFieldDelta',include_stale=True)
  self.assertTrue(any(x['validity']=='superseded' for x in superseded))
  self.assertEqual(find(self.c,symbol='ApplyFieldDelta')[0]['rev'],self.rev)
  # a delta stamped with the old baseline is now stale, not silently merged
  self.assertTrue(ingest(self.c,self.delta(0,rev='1'*40))['stale'])
if __name__=='__main__':unittest.main()
