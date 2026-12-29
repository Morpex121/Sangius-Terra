from pathlib import Path
import sys,json,re,hashlib,shutil
tag=sys.argv[1]
assert re.fullmatch('[a-zA-Z0-9]+',tag)
D=Path('C:/Temp/TLR3A')/tag
R=D/'runs'
A=Path('C:/Temp/TLRA-01')
B=Path('../TerraLab-NY-2027-Win64-R3')
def sha(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def hashes(root):return {p.relative_to(root).as_posix():sha(p) for p in root.rglob('*') if p.is_file()}
src=D/'Windows'
exe='Game/Binaries/Win64/Game.exe'
stamp=(D/'stamp.txt').read_text().strip()
assert 'BUILD SUCCESSFUL' in (D/'uat.log').read_text(errors='replace')
assert stamp.encode('utf-16le') in (src/exe).read_bytes(), 'wrong stamp'
assert not B.exists()
stage=hashes(src)
shutil.copytree(src,B)
assert hashes(B)==stage
for name in ['Play-TerraLab','Play-Support-Lab']:
 args='-TerraSupportLab -ExecCmds="TL.Support Show"' if 'Support' in name else ''
 with (B/(name+'.cmd')).open('x') as out:
  out.write('@echo off\nsetlocal\ncd /d "%~dp0"\nstart "TerraLab R3" "%~dp0Game\\Binaries\\Win64\\Game.exe" -d3d12 -windowed -ResX=1280 -ResY=720 -NoSplash -UserDir="%LOCALAPPDATA%\\TerraLab-R3\\'+name+'" '+args+'\n')
with (D/'stage.json').open('x') as out:json.dump(stage,out,indent=2)
with (D/'release.json').open('x') as out:json.dump(hashes(B),out,indent=2)
with (D/'exe.sha256').open('x') as out:out.write(stage[exe])
R.mkdir()
for name in ('keys.json','plan.json'):shutil.copyfile(A/name,R/name)
for f in A.glob('*.commands'):
 if not re.match('^(K.*r[123]|P0[1-8](x[23])?|F.*|G.*|ECycle.|EIce.|Z00r.|S..r1)$',f.stem):continue
 s=f.read_text(encoding='utf-8-sig').strip()
 if f.stem.startswith(('G','ECycle','EIce')):
  s='DEFER '*8+'GetAll RunePhysicsComponent MagicInjectionJBySource,'+s
 with (R/f.name).open('x') as out:out.write(s)
print(stamp,len(stage),len(list(R.glob('*.commands'))))
