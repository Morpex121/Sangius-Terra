"""Round trip against a disposable database. Only the local helper executes."""
import sys,tempfile,subprocess
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from kb import *
from build_context import context
from ingest_package import ingest,zipfile
def demo(path):
 with tempfile.TemporaryDirectory() as folder:
  root=Path(folder);source_db=connect(path);control=connect(root/'work.sqlite',True)
  source_db.backup(control)
  count=control.execute('SELECT count(*) FROM conflicts').fetchone()[0]
  packages=[]
  for key in 'ABCDE':
   d=root/key;d.mkdir();out=d/'agent.zip'
   context(source_db,out,task='TASK-'+key)
   with zipfile.ZipFile(out) as z:
    for n in ('MANIFEST.json','items.json','notes.md'):(d/n).write_bytes(z.read(n))
   items=json.loads(read(d/'items.json'))
   items[0]['data']=dict(status='NOT_RUN',observation='offline simulation '+key)
   items.append(dict(id='demo:shared',kind='statuses',systems=['SPH'],data=dict(variant=key)))
   (d/'items.json').write_text(dump(items),encoding='utf-8')
   (d/'notes.md').write_text('Synthetic response '+key,encoding='utf-8')
   subprocess.run([sys.executable,str(HOME/'examples/return_delta.py'),'worker-'+key],cwd=d,check=True)
   packages.append(d/'knowledge-delta.zip')
  for p in packages:
   assert not ingest(control,p)['stale']
   assert ingest(control,p)['duplicate']
  conflicts=control.execute('SELECT count(*) FROM conflicts').fetchone()[0]-count
  assert conflicts==10
  print(dump(dict(agents=5,claims=10,conflict_pairs=conflicts,repeat_imports=5,source_unchanged=True)))
  source_db.close();control.close()
if __name__=='__main__':demo(sys.argv[1] if len(sys.argv)>1 else DB)
