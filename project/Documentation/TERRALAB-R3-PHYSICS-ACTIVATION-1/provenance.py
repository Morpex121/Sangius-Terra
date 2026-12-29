"""A1 custody. Run once after serial queue finishes, from central root."""
import hashlib,subprocess,json,zipfile
from pathlib import Path
B=Path(__file__).parent
A=B.parent/'TERRALAB-R2-PHYSICS-RUNE-AUDIT-1'
D=Path('C:/Temp/TLR3A/A1')
U=D/'runs'
def read(p):return p.read_text(encoding='utf-8-sig')
def git(*a):return subprocess.check_output(['git',*a]).decode().strip()
def sha(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def audit(root,reference):
 actual={p.relative_to(root).as_posix():sha(p) for p in root.rglob('*') if p.is_file()}
 assert actual==reference,actual.keys()^reference.keys()
 return actual
def save(name,value):
 with (B/name).open('x',encoding='utf8') as f:json.dump(value,f,indent=2,ensure_ascii=False);f.write('\n')
stamp=read(D/'stamp.txt').strip()
commit=stamp.split('-')[0]
assert len(commit)==40 and not git('diff','--name-only',commit,'--','Game/Source','Game/Config','Game/Game.uproject')
old=json.loads(read(A/'BUILD-PROVENANCE.json'))['original_and_final_files']
base=Path('../TerraLab-NY-2027-Win64-R2')
r2=audit(base,{k:v['sha256'] for k,v in old.items()})
stage=audit(D/'Windows',json.loads(read(D/'stage.json')))
r3=base.with_name(base.name[:-1]+'3')
release=audit(r3,json.loads(read(D/'release.json')))
assert stage.items()<=release.items() and len(r2)==56 and len(release)==55
exe='Game/Binaries/Win64/Game.exe'
assert stamp.encode('utf-16le') in (r3/exe).read_bytes()
runs=list(U.glob('*/run.json'))
assert len(runs)==395,len(runs)
for p in runs:
 rec=json.loads(read(p))
 assert rec['verified'] and rec['stamp']==stamp and stamp in read(p.parent/'game.log')
z=Path('../TerraLab-R3-evidence-A1.zip')
files=[p for p in U.rglob('*') if p.is_file() and p.suffix!='.ini']
files.extend(p for p in D.iterdir() if p.is_file())
files.extend((D/'Windows').glob('Manifest*.txt'))
files.extend(D.parent.glob('editor?.txt'))
files.extend(Path('C:/Temp/ue-runs').glob('build-20261221-00*.log*'))
raw={}
with zipfile.ZipFile(z,'x',zipfile.ZIP_DEFLATED,compresslevel=2) as out:
 for p in sorted(files):
  k=p.relative_to(D).as_posix() if p.is_relative_to(D) else 'build/'+p.name
  assert k not in raw
  raw[k]=sha(p)
  out.write(p,k)
 out.writestr('RAW.sha256',''.join(v+'  '+k+'\n' for k,v in raw.items()))
with zipfile.ZipFile(z) as f:
 for k,h in raw.items():assert hashlib.sha256(f.read(k)).hexdigest()==h
save('RAW-ARCHIVE.json',dict(file=z.resolve().as_posix(),sha256=sha(z),bytes=z.stat().st_size,entries=len(raw),index='RAW.sha256',base='runs/',excluded='ini and staged binaries'))
save('BUILD-PROVENANCE.json',dict(source=commit,tree=git('rev-parse',commit+'^{tree}'),stamp=stamp,engine='5.8.4 CL58902052',target='Win64 Development Game D3D12',binary=exe,sha256=release[exe],stage=stage,release=release,R2_source='UNKNOWN',R2_rechecked=r2,logs=len(runs),dirty_before=read(D/'before.txt').splitlines(),dirty_after_build=read(D/'after.txt').splitlines(),evidence='RAW-ARCHIVE.json / uat.log + Windows/Manifest* + build/'))
print(len(raw),sha(z),release[exe])
