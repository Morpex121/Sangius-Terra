from pathlib import Path
import hashlib,shutil,json
D=Path('C:/Temp/TLR3A/Alpha13')
B=Path('../TerraLab-Genesis-Alpha13')
src=D/'Windows'
exe='Game/Binaries/Win64/Game.exe'
def sha(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def hashes(root):return {p.relative_to(root).as_posix():sha(p) for p in root.rglob('*') if p.is_file()}
stamp=(D/'stamp.txt').read_text().strip()
assert 'BUILD SUCCESSFUL' in (D/'uat.log').read_text(errors='replace')
assert stamp.encode('utf-16le') in (src/exe).read_bytes()
assert not B.exists()
stage=hashes(src)
shutil.copytree(src,B)
assert hashes(B)==stage
for name,args in [('Play-Forest','-TerraForestRestore -TerraBuildYard -TerraFord'),('Play-TerraLab',''),('Play-Support-Lab','-TerraSupportLab -ExecCmds="TL.Support Show"')]:
 with (B/(name+'.cmd')).open('x') as out:
  out.write('@echo off\nsetlocal\ncd /d "%~dp0"\nstart "TerraLab Genesis Alpha13" "%~dp0Game\\Binaries\\Win64\\Game.exe" -d3d12 -windowed -ResX=1280 -ResY=720 -NoSplash -UserDir="%LOCALAPPDATA%\\TerraLab-Genesis-Alpha13\\'+name+'" '+args+'\n')
shutil.copyfile(Path(__file__).with_name('GENESIS-13-RU.md'),B/'README-RU.md')
with (D/'stage.json').open('x') as out:json.dump(stage,out,indent=2)
with (D/'release.json').open('x') as out:json.dump(hashes(B),out,indent=2)
print(stamp,stage[exe],len(stage))
