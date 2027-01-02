"""Build a smaller snapshot from an explicit allowlist. No local or delta sources."""
from kb import *
import argparse,shutil,tempfile
from build_index import run
from validate import validate
def stage(root,dest):
 root=Path(root);dest=Path(dest)
 names=['manifests/INTEGRATION-STATUS.json','manifests/CONTROL.json','manifests/SYSTEMS.json',
 'manifests/SOURCE-BASELINE.json','manifests/RESEARCH-INVENTORY.csv','TL-DS/REF/AUDIT/FINDINGS.csv',
 'TL-DS/WORK/STATE.tsv','project/Documentation/TERRALAB-R2-PHYSICS-RUNE-AUDIT-1/RUNE-INVENTORY.csv',
 'evidence/877a84ad/A.csv','evidence/877a84ad/B.csv','project/Documentation/GAME-DESIGN-CANON.md',
 'knowledge/curated.json','knowledge/history.jsonl','knowledge/CODEX-BRIEFS-2026-12-DIGEST.md']
 names+=['knowledge/imp2-import.json','knowledge/ce1-import.json','knowledge/kb3-curation.json','project/External/SPF/Evidence/thermal-bridge-parity.json']
 names+=sorted(p.relative_to(root).as_posix() for p in (root/'research/terralab-convergence-implementation-2').rglob('*') if p.is_file())
 names+=sorted(p.relative_to(root).as_posix() for p in (root/'research/terralab-convergence-engine-1').rglob('*') if p.is_file())
 names+=sorted(p.relative_to(root).as_posix() for p in (root/'project/Source').rglob('*') if p.suffix.lower() in {'.h','.cpp','.hpp','.inl','.cs','.usf','.ush'} and p.is_file())
 names=list(dict.fromkeys(names))
 for n in names:
  p=root/n
  if not p.is_file():continue
  if p.is_symlink() or not p.resolve().is_relative_to(root.resolve()):raise ValueError(n)
  b=p.read_bytes()
  if re.search(rb'(?i)\b[a-z]:[\\/](?:Users|Temp|Windows|Program Files)[\\/]|/home/\w+/|[\w.%-]+@[\w.-]+\.[a-z]{2,}|\b(?:ghp_|github_pat_|AKIA)[a-z0-9_]{14,}|-----BEGIN (?:RSA |EC )?PRIVATE KEY',b):raise ValueError('review before export '+n)
  (dest/n).parent.mkdir(exist_ok=True,parents=True);(dest/n).write_bytes(b)
def restore(c,dest):
 dest=Path(dest)
 if dest.exists():raise ValueError('use a new folder')
 if c.execute("SELECT 1 FROM sources WHERE origin<>'mirror' LIMIT 1").fetchone():raise ValueError('only clean portable databases')
 for r in c.execute('SELECT sid,path,sha FROM sources WHERE active=1'):
  p=dest/safe_path(r['path']);b=payload(c,r['sid'])
  if sha(b)!=r['sha']:raise ValueError('source drift')
  p.parent.mkdir(parents=True,exist_ok=True)
  with p.open('xb') as f:f.write(b)
if __name__=='__main__':
 a=argparse.ArgumentParser(description=__doc__);a.add_argument('--root',type=Path,default=ROOT);a.add_argument('--db',type=Path,required=True);a.add_argument('--restore',type=Path);o=a.parse_args()
 if o.restore:restore(connect(o.db),o.restore)
 else:
  if o.db.exists():sys.exit('choose a new path; no overwrite')
  with tempfile.TemporaryDirectory() as d:
   stage(o.root,d);run(d,o.db)
  print(dump(validate(connect(o.db),True)))
