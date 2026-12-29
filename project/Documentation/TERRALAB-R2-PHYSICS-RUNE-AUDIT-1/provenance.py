from pathlib import Path
import hashlib,json,subprocess,re,sys
D=Path('C:/Users/Hasee/Desktop/projekt/TerraLab-NY-2027-Win64-R2')
out=Path('C:/Temp/TLRA-01')
out.mkdir(exist_ok=True)
def sha(f):return hashlib.sha256(f.read_bytes()).hexdigest()
def git(*a):return subprocess.check_output(['git',*a]).decode().strip()
src=git('rev-parse','accd2fca')
files={p.relative_to(D).as_posix():dict(sha256=sha(p),bytes=p.stat().st_size) for p in D.rglob('*') if p.is_file()}
stage=Path("C:/Temp/TerraNY-05/Windows")
for f in stage.rglob('*'):
 if f.is_file():
  rel=f.relative_to(stage).as_posix()
  assert sha(f)==files[rel]['sha256'],rel
assert not git('diff','--name-only',src,'HEAD','--','Game/Source','Game/Config','Game/Game.uproject')
print(len(files),sum(x['bytes'] for x in files.values()),files['Game/Binaries/Win64/Game.exe'])
print('identical current local binary',sha(Path("Game/Binaries/Win64/Game.exe"))==files['Game/Binaries/Win64/Game.exe']['sha256'])

from extract import A,read,checked
before=json.loads(read(out/'before.json'))
assert files==before
log=checked('Flags')
stagefiles=[f for f in stage.rglob('*') if f.is_file()]
ufs=read(stage/'Manifest_UFSFiles_Win64.txt').splitlines()
data=[Path('Game/Game.uproject'),*Path('Game/Config').rglob('*.ini'),Path('Game/docs/data/materials.csv'),Path('Game/docs/data/runes.csv')]
src_files={}
for p in data:
 if git('ls-files',p.as_posix()):
  blob=subprocess.check_output(['git','show',src+':'+p.as_posix()])
  src_files[p.as_posix()]={'candidate_blob_sha256':hashlib.sha256(blob).hexdigest(),'disk_sha256':sha(p)}
external=[Path('C:/Temp/TerraNY-05.log'),Path('C:/Temp/TLNY-release05.sha256')]
for k in ('04empty1','05aBenchmark'):
 external.extend(p for p in Path('C:/Temp/TLNY-'+k).glob('*') if p.is_file())
result=dict(package=D.as_posix(),binary='Game/Binaries/Win64/Game.exe',source_link='UNKNOWN',candidate=src,baseline=git('rev-parse','6bbb2ae4'),engine='5.8.4 CL58902052 Win64 Development',map='/Game/SangiusTerra/L_TerraLab',original_and_final_files=files,same_before_after=True,stage=stage.as_posix(),identical_stage_count=len(stagefiles),candidate_inputs=src_files,external_evidence={p.as_posix():sha(p) for p in external},configured_plugins=json.loads(read(data[0]))['Plugins'],mounted_plugins=re.findall(r'LogPluginManager: Mounting (.*)',log),settings=[l.strip() for l in log.splitlines() if re.search(r'(?:ST.Wms.|sg.ViewDistanceQuality|sg.ShadowQuality|sg.EffectsQuality|r.ScreenPercentage|r.VSync|t.MaxFPS).*? = "',l) and len(l)<220],ufs_counts={key:sum(key.lower() in l.lower() for l in ufs) for key in ('/Data/Materials/','/Data/Runes/','/L_TerraLab','.umap')},cooked_assets='Container digests only. Individual loaded asset byte identity UNKNOWN.',hardware=dict(cpu='i5-10200H',ram_visible_B=34174521344,gpu='RTX 3060 Laptop',driver='621.47',vram_MiB=6144),raw=out.as_posix())
with (A/'BUILD-PROVENANCE.json').open('x',encoding='utf8') as f:json.dump(result,f,indent=2,ensure_ascii=False)
print(len(stagefiles),result['settings'],result['ufs_counts'])
