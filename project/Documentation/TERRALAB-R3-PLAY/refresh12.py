from pathlib import Path
import hashlib, shutil, json, os
D=Path('C:/Temp/TLR3A/Alpha12Tab')
B=Path('../TerraLab-Genesis-Alpha12')
src=D/'Windows'
exe='Game/Binaries/Win64/Game.exe'
def sha(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def hashes(root):return {p.relative_to(root).as_posix():sha(p) for p in root.rglob('*') if p.is_file()}
stamp=(D/'stamp.txt').read_text().strip()
assert 'BUILD SUCCESSFUL' in (D/'uat.log').read_text(errors='replace')
assert stamp.encode('utf-16le') in (src/exe).read_bytes()
old=json.loads((D.parent/'Alpha12/release.json').read_text())
stage=hashes(src)
assert stage.keys()==json.loads((D.parent/'Alpha12/stage.json').read_text()).keys()
paths={name:src/name for name in stage}
paths['README-RU.md']=Path(__file__).with_name('GENESIS-12-RU.md')
expected={**old,**stage,'README-RU.md':sha(paths['README-RU.md'])}
diff=[n for n in paths if old[n]!=expected[n]]
for n in diff:
 assert sha(B/n)==old[n],n
for n in diff:
 tmp=(B/n).with_suffix((B/n).suffix+'.new12')
 assert not tmp.exists()
 shutil.copyfile(paths[n],tmp)
 assert sha(tmp)==expected[n]
 os.replace(tmp,B/n)
assert all(sha(B/n)==v for n,v in expected.items())
(D/'stage.json').write_text(json.dumps(stage,indent=2))
(D/'release.json').write_text(json.dumps(expected,indent=2))
print(stamp,stage[exe],len(stage),len(diff))
