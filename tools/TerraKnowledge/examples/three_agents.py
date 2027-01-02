"""Three independent Haiku-style agents: package, parallel return, sequential ingest."""
import sys,tempfile,subprocess,hashlib,json
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from kb import *
from build_context import context
from ingest_package import ingest,zipfile
def demo(path):
 before=hashlib.sha256(Path(path).read_bytes()).hexdigest()
 with tempfile.TemporaryDirectory() as folder:
  root=Path(folder);source_db=connect(path);control=connect(root/'work.sqlite',True)
  source_db.backup(control)
  count=control.execute('SELECT count(*) FROM conflicts').fetchone()[0]
  packages=[];dirs=[]
  for key in 'ABC':
   d=root/key;d.mkdir();out=d/'agent.zip'
   context(source_db,out,task='TASK-'+key)
   with zipfile.ZipFile(out) as z:
    for n in ('MANIFEST.json','items.json','notes.md'):(d/n).write_bytes(z.read(n))
   items=json.loads(read(d/'items.json'))
   items[0]['data']=dict(status='NOT_RUN',observation='offline simulation '+key)
   items.append(dict(id='demo:shared',kind='statuses',systems=['SPH'],data=dict(variant=key)))
   (d/'items.json').write_text(dump(items),encoding='utf-8')
   (d/'notes.md').write_text('Synthetic response '+key,encoding='utf-8')
   dirs.append(d);packages.append(d/'knowledge-delta.zip')
  def respond(d):
   subprocess.run([sys.executable,str(HOME/'examples/return_delta.py'),'worker-'+d.name],cwd=d,check=True)
   return d/'knowledge-delta.zip'
  with ThreadPoolExecutor(max_workers=3) as ex:
   packages=list(ex.map(respond,dirs))
  # coordinator is the only writer and ingests sequentially
  first=[ingest(control,p) for p in packages]
  repeated=[ingest(control,p) for p in packages]
  assert all(not x['stale'] for x in first)
  assert all(x['duplicate'] for x in repeated)
  conflicts=control.execute('SELECT count(*) FROM conflicts').fetchone()[0]-count
  assert conflicts==3,conflicts
  assert control.execute('SELECT count(*) FROM packages').fetchone()[0]==3
  print(dump(dict(agents=3,claims=9,conflict_pairs=conflicts,repeat_imports=3,
   source_unchanged=before==hashlib.sha256(Path(path).read_bytes()).hexdigest())))
  source_db.close();control.close()
if __name__=='__main__':demo(sys.argv[1] if len(sys.argv)>1 else DB)
