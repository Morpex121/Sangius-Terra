"""Offline process boundary: pinned archives, isolated scratch dirs, no runtime permission."""
import hashlib, json, os, subprocess, sys, tarfile
from pathlib import Path
base=Path(__file__).resolve().parents[2]
root=Path(sys.argv[1]).resolve()
root.mkdir(parents=True,exist_ok=True)
results={}
def run(name,cwd,*args):
    log=root/(name+'.log')
    proc=subprocess.run(list(map(str,args)),cwd=cwd,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
                        env=dict(os.environ,PYTHONUTF8='1',PYTHONDONTWRITEBYTECODE='1'))
    log.write_bytes(proc.stdout)
    results[name]=dict(exit=proc.returncode,command=list(map(str,args)),cwd=cwd.as_posix(),
        bytes=len(proc.stdout),sha256=hashlib.sha256(proc.stdout).hexdigest())
    (root/(sys.argv[2]+'.json')).write_text(json.dumps(results,indent=2),encoding='utf8')
    print(name,proc.returncode,flush=True)
    return proc.returncode==0
def extract(name,pin,*paths):
    dest=root/name
    dest.mkdir()
    repo=base.parent/'SangiusAdaptiveRuntime' if name=='sar' else base
    archive=root/(name+'.tar')
    subprocess.run(['git','-C',repo,'archive','--format=tar','-o',archive,pin,*paths],check=True)
    with tarfile.open(archive) as tf:tf.extractall(dest,filter='data')
    return dest
py=sys.executable
if sys.argv[2]=='offline':
    wgs=base.parent/'Game-WGS'
    os.environ['GIT_OPTIONAL_LOCKS']='0'
    if subprocess.check_output(['git','rev-parse','HEAD'],cwd=wgs).strip()!=b'4da50c0d1ef1611cf7d5e9463a0f1f04c8acaafa' or subprocess.check_output(['git','status','--porcelain'],cwd=wgs):
        raise SystemExit('WGS pin or status mismatch')
    sar=root/'sar-exact'
    old=Path(os.environ['TEMP'])/'opencode/sar-integration-ready-1'
    pin='2da7c2167df124ee42071fdf8fc063f32f5c5c40'
    if subprocess.check_output(['git','rev-parse','HEAD'],cwd=old).strip().decode()!=pin or subprocess.check_output(['git','status','--porcelain'],cwd=old):
        raise SystemExit('SAR pin or status mismatch')
    subprocess.run(['git','clone','--no-hardlinks','--no-checkout','--branch','sar/integration-ready-1',base.parent/'SangiusAdaptiveRuntime',sar],check=True)
    subprocess.run(['git','read-tree',pin],cwd=sar,check=True)
    for line in subprocess.check_output(['git','-c','core.quotePath=false','ls-files','-s'],cwd=sar).decode().splitlines():
        meta,name=line.split('\t',1)
        b=(old/name).read_bytes()
        def blob(raw):return hashlib.sha1(b'blob '+str(len(raw)).encode()+b'\0'+raw).hexdigest()
        if meta.split()[1] not in [blob(b),blob(b.replace(b'\r\n',b'\n'))]:raise ValueError(name)
        (sar/name).parent.mkdir(exist_ok=True,parents=True)
        (sar/name).write_bytes(b)
    extract('wms','89026028328ef287a6b189b829c6162c6d2096b6','docs/WMS/WMS-01B-R2')
    extract('am','377004545ea54cff1089f810b3b72f3162b5c713','Game/docs/AM-SPH-PHYSICAL-CANDIDATE-1')
    run('wgs-tests',wgs,py,'-m','unittest','discover','-s','tools/wgs/tests','-v')
    run('world',wgs,py,'Game/docs/data/world/check_world.py')
    run('wgs-smoke',wgs,py,'tools/wgs/integration_candidate_smoke.py')
    run('sar-shadow',sar,py,'-c',"""import json,pathlib,sys
sys.path.insert(0,'Core/python')
from sar.integration_ready.proposal_api import run_shadow_replay
r=run_shadow_replay(json.loads(pathlib.Path('Data/IntegrationReady/observe_only_shadow_traces.json').read_text(encoding='utf8')))
print(json.dumps(r))
assert r['all_matched'] and not r['side_effects_detected'] and r['steps_passed']==22""")
elif sys.argv[2]=='native':
    sar=root/'sar-exact'
    am=root/'am/Game/docs/AM-SPH-PHYSICAL-CANDIDATE-1'
    wms=root/'wms/docs/WMS/WMS-01B-R2'
    if run('am-build',am,'powershell','-ExecutionPolicy','Bypass','-File','tools/build_native.ps1','-BuildDir',root/'ambin','-LogPath',root/'am-msvc.log'):
        run('am-tests',am,root/'ambin/candidate_tests.exe','--out',root/'am-tests.json')
    if run('wms-build',wms,wms/'core/build.bat',root/'wmsbin'):
        for suite in ['artifacts','r1-suite','r2-suite']:
            run('wms-'+suite,wms,root/'wmsbin/wms01b_r2_tests.exe','--'+suite,wms,'--sandbox',root/('scratch-'+suite),'--report',root/(suite+'.json'))
    if run('sar-build',sar,'powershell','-ExecutionPolicy','Bypass','-File','Tools/build_core.ps1'):
        run('sar-tests',sar,py,'-m','unittest','discover','-s','Tests','-v')
        run('sar-native',sar,sar/'Core/bin/sar_tests.exe')
else: raise SystemExit('offline or native')
sys.exit(int(any(v['exit'] for v in results.values())))
