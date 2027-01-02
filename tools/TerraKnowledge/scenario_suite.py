"""End-to-end context scenario suite: budget, linked split, chunks, records, sources."""
import argparse,hashlib,json,os,sqlite3,subprocess,sys,tempfile,time,zipfile,zlib
from pathlib import Path
HOME=Path(__file__).resolve().parent
def sha(b):return hashlib.sha256(b).hexdigest()
SCENARIOS=[
 ('S01-SPH-hydrodynamics',['--system','SPH','--include-dependencies','--target','SMALL']),
 ('S02-ARS-spatial-index',['--system','ARS','--target','STANDARD']),
 ('S03-WMS-world-persistence',['--task','TASK-A','--target','STANDARD']),
 ('S04-WGS-remote-simulation',['--system','WGS','--include-dependencies','--target','SMALL']),
 ('S05-thermal-phase',['--system','HEAT','--include-dependencies','--target','EXTENDED']),
 ('S06-electricity-magnetism',['--system','EM','--include-dependencies','--target','STANDARD']),
 ('S07-SMS-destruction',['--task','TASK-D','--target','STANDARD']),
 ('S08-adaptive-time',['--system','ADAPT','--target','MICRO']),
 ('S09-mass-forest-fire',['--system','FOREST','--include-dependencies','--target','STANDARD']),
 ('S10-rune-interactions',['--system','RUNES','--target','MICRO']),
 ('S11-physical-visualization',['--system','VIS','--target','SMALL']),
 ('S12-cross-system-transaction',['--task','TASK-B','--target','STANDARD']),
 ('S13-R3-activation',['--task','TASK-R3-ACTIVATION','--target','MICRO']),
 ('S14-SMS-support-loss',['--task','TASK-SMS-SUPPORT-LOSS','--target','CUSTOM','--budget-kib','64']),
 ('S15-world-first',['--task','TASK-WORLD-FIRST','--target','EXTENDED']),
 ('S16-IMP2-04A-persistence',['--task','IMP2-04A','--target','SMALL']),
 ('S17-IMP2-04B-physics',['--task','IMP2-04B','--target','STANDARD']),
 ('S18-IMP2-04C-runtime',['--task','IMP2-04C','--target','MICRO']),
 ('S19-IMP2-03A-review',['--task','IMP2-03A','--target','SMALL']),
]
DEPTH={'MICRO':1,'SMALL':1,'STANDARD':2,'EXTENDED':2,'CUSTOM':2}
def deps(c,systems,depth):
 seen=set(systems);q=list(seen)
 for _ in range(depth):
  nxt=set()
  for a in q:
   nxt.update(r[0] for r in c.execute("SELECT dst FROM dependencies WHERE src=? AND rel='DEPENDS_ON' AND confidence IN ('declared','confirmed')",(a,)))
  q=sorted(nxt-seen);seen.update(q)
 return sorted(seen)
def expected_mandatory(c,args,profile,systems):
 scope=set(deps(c,systems,DEPTH[profile])) if '--include-dependencies' in args else set(systems)
 exp={r[0] for r in c.execute("SELECT id FROM evidence WHERE kind='decisions' AND proof='owner' AND validity='approved'")}
 for s in scope:
  if c.execute("SELECT 1 FROM evidence WHERE id=? AND kind='systems' AND origin='mirror' AND validity NOT IN ('superseded','stale-source','stale-revision')",(s,)).fetchone():exp.add(s)
 for row in c.execute("SELECT e.id,e.validity FROM evidence e WHERE e.kind='contracts' AND e.origin='mirror' AND e.validity NOT IN ('candidate','proposal','rejected','obsolete','superseded','stale-source','stale-revision')"):
  tags=[x[0] for x in c.execute("SELECT t.system FROM tags t JOIN facts f USING(fid) WHERE f.id=?",(row[0],))]
  if not any(t in scope for t in tags):continue
  if row[1]=='historical' and 'RUNES' not in scope:continue
  exp.add(row[0])
 return exp
def check(db,out,args,profile,result,elapsed,source_db):
 c=sqlite3.connect(db);c.row_factory=sqlite3.Row
 try:
  parts=[];ids=[];all_paths=set();chunks={}
  for i,info in enumerate(result['parts'],1):
   p=Path(info['path'])
   with zipfile.ZipFile(p) as z:
    assert z.testzip() is None,(p,'CRC')
    files={n:z.read(n) for n in z.namelist()}
   total=sum(len(b) for b in files.values())
   assert total<=result['budget_bytes'],(p,'budget',total,result['budget_bytes'])
   assert total==info['bytes'],(p,'bytes')
   m=json.loads(files['MANIFEST.json']);cats=json.loads(files['categories.json']);link=json.loads(files['LINKAGE.json'])
   assert (m['part'],m['parts'])==(i,result['total_parts'])
   assert (link['part'],link['parts'])==(i,result['total_parts'])
   assert (cats['part'],cats['parts'])==(i,result['total_parts'])
   assert len(link['siblings'])==result['total_parts']-1
   for sib in link['siblings']:assert (p.parent/sib).is_file(),('missing sibling',sib)
   for line in files['SHA256SUMS'].decode().splitlines():
    h,n=line.split('  ',1);assert n in files and sha(files[n])==h,(p,'sha',n)
   for line in files['knowledge.jsonl'].decode().splitlines():
    if line:ids.append(json.loads(line)['id'])
   for line in files['research.jsonl'].decode().splitlines():
    if line:ids.append(json.loads(line)['id'])
   for line in files['forbidden.jsonl'].decode().splitlines():
    if line:ids.append(json.loads(line)['id'])
   all_paths.update(m['included_sources'])
   for ch in m['chunked_sources']:
    chunks.setdefault((ch['path'],ch['sha256']),[]).append((ch['offset'],ch['length'],files[ch['name']]))
   assert isinstance(cats['excluded'],dict) and 'counts' in cats['excluded']
   assert 'relevant_sources' in cats['categories']
   parts.append((files,m,cats))
  assert len(ids)==len(set(ids)),'duplicate record ids'
  included={i for _,m,_ in parts for i in m['included_record_ids']}
  assert included==set(ids),'manifest record coverage'
  for files,m,cats in parts:
   for p in m['included_sources']:
    if p in files:
     r=c.execute("SELECT b.body FROM sources s JOIN blobs b USING(sha) WHERE s.path=? AND s.active=1 AND s.origin='mirror'",(p,)).fetchone()
     assert r is not None and files[p]==zlib.decompress(r[0]),(p,'source bytes')
  full=set()
  for files,m,cats in parts:
   for p in m['included_sources']:
    if p in files:full.add(p)
  for (path,h),entries in chunks.items():
   entries.sort();data=b''.join(x[2] for x in entries);assert sha(data)==h,(path,'chunk sha')
   r=c.execute("SELECT b.body FROM sources s JOIN blobs b USING(sha) WHERE s.path=? AND s.active=1 AND s.origin='mirror'",(path,)).fetchone()
   assert r is not None and data==zlib.decompress(r[0]),(path,'chunk bytes')
   pos=0
   for off,ln,b in entries:assert off==pos and ln==len(b),(path,'chunk offsets');pos+=ln
  assert all_paths<=(full|{k[0] for k in chunks}),'missing source payload'
  m0=parts[0][1];systems=m0['systems'];dresult=m0['dependencies']
  exp=expected_mandatory(c,args,profile,systems)
  missing=sorted(exp-set(ids));assert not missing,('missing mandatory',missing[:5],len(missing))
  if '--task' in args:
   task=args[args.index('--task')+1];assert task in ids,('missing task',task)
  assert result['categories']['owner_decisions']==17,result['categories']
  if '--include-dependencies' in args:
   assert dresult==deps(c,systems,DEPTH[profile]),'dependency closure'
  return dict(parts=result['total_parts'],archive_bytes=result['archive_bytes'],unpacked_bytes=result['bytes'],
   budget_bytes=result['budget_bytes'],records=result['records'],sources=result['sources'],
   mandatory_expected=len(exp),mandatory_missing=0,split=bool(result['split']),
   profile=result['profile'],systems=sorted(systems),dependencies=dresult,
   categories=result['categories'],chunks=len({k[0] for k in chunks}))
 finally:c.close()
def run_suite(db,outdir,include_build=True):
 db=Path(db).resolve();outdir=Path(outdir);outdir.mkdir(parents=True,exist_ok=True)
 suite=[]
 for name,args in SCENARIOS:
  out=outdir/(name+'.zip')
  for p in outdir.glob(name+'.part*.zip'):p.unlink()
  if out.exists():out.unlink()
  t0=time.perf_counter()
  raw=subprocess.check_output([sys.executable,str(HOME/'build_context.py'),'--db',str(db),'--out',str(out),*args],env={**os.environ,'PYTHONUTF8':'1'}).decode('utf-8')
  elapsed=time.perf_counter()-t0
  r=json.loads(raw);chk=check(db,out,args,r['profile'],r,elapsed,db)
  suite.append(dict(scenario=name,args=args,prep_seconds=round(elapsed,3),outputs=[Path(x['path']).name for x in r['parts']],**chk))
 return dict(db=str(db),scenarios=len(suite),passed=len(suite),max_prep_seconds=max(x['prep_seconds'] for x in suite),
  max_archive_bytes=max(x['archive_bytes'] for x in suite),max_unpacked_bytes=max(x['unpacked_bytes'] for x in suite),
  split_scenarios=sum(1 for x in suite if x['split']),results=suite)
if __name__=='__main__':
 a=argparse.ArgumentParser(description=__doc__);a.add_argument('--db',type=Path,required=True);a.add_argument('--out',type=Path,required=True);a.add_argument('--workdir',type=Path)
 o=a.parse_args()
 if o.workdir:
  o.workdir.mkdir(parents=True,exist_ok=True);r=run_suite(o.db,o.workdir)
 else:
  with tempfile.TemporaryDirectory() as d:r=run_suite(o.db,d)
 o.out.parent.mkdir(parents=True,exist_ok=True);o.out.write_text(json.dumps(r,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
 print(json.dumps({k:v for k,v in r.items() if k!='results'},ensure_ascii=False))
