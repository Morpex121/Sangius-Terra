"""Materialize exact Git blobs, never a checkout or ignored build products."""
import hashlib, json, subprocess, sys
from pathlib import Path
src='c96827ecf01a8b8d1eb8e7b8d9bf155b37b3dc96'
r2='89026028328ef287a6b189b829c6162c6d2096b6'
base=Path(__file__).resolve().parents[3]
out=Path(sys.argv[1]).resolve()
out.mkdir(parents=True,exist_ok=False)
def git(*a):
    return subprocess.check_output(['git','-C',base,*a])
manifest={}
def extract(pin,prefix,target,accept):
    for line in git('ls-tree','-rz',pin,prefix).split(b'\0'):
        if not line: continue
        meta,path=line.split(b'\t',1)
        mode,kind,oid=meta.decode().split()
        rel=Path(path.decode()).relative_to(prefix)
        if not accept(rel): continue
        assert mode in ('100644','100755') and kind=='blob' and '..' not in rel.parts
        b=git('cat-file','blob',oid)
        assert hashlib.sha1(b'blob '+str(len(b)).encode()+b'\0'+b).hexdigest()==oid
        dst=out/target/rel
        dst.parent.mkdir(parents=True,exist_ok=True)
        dst.write_bytes(b)
        manifest[dst.relative_to(out).as_posix()]=[pin,oid,len(b),hashlib.sha256(b).hexdigest()]
extract(src,'Game/Source/Game/WMS','Game/Source/Game/WMS',lambda p:True)
extract(r2,'docs/WMS/WMS-01B-R2','tests',lambda p:p.parts[0]=='effective' or p.name in ('wms_tests.cpp','wms_r1_tests.cpp'))
extract(src,'docs/WMS/WMS-01C-R2/tools','.',lambda p:p.name=='wms_ext_writer.cpp')
(out/'blobs.json').write_text(json.dumps(manifest,indent=2),encoding='utf8')
print(len(manifest),'exact blobs')

