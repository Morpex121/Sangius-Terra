#!/usr/bin/env python3
"""100,000-tree disk recovery experiment, independent of run.py. Linux/WSL."""
import argparse,subprocess as sp,sys,tempfile,shutil,hashlib,json,time,resource
from pathlib import Path
P=Path(__file__).resolve().parent
ap=argparse.ArgumentParser(description=__doc__)
ap.add_argument('--out',required=True,type=Path)
ap.add_argument('--guard',action='store_true',help='Use 0001..6 with experimental storage guard. Default A.')
ap.add_argument('--workdir',type=Path,default=Path('/tmp'),help='Existing scratch parent on test filesystem')
args=ap.parse_args();d=args.out.resolve()
if d.is_relative_to(P):sys.exit('Use a NEW path outside LAB')
d.mkdir(parents=True,exist_ok=False)
with tempfile.TemporaryDirectory(prefix='tl-forest-',dir=args.workdir.resolve()) as td:
    root=Path(td)
    shutil.copytree(P/'common',root,dirs_exist_ok=True)
    for n in range(1,7+int(args.guard)):
        if n==7:patch=P/'experimental/storage-guard.patch'
        else:patch,=(P/'patches').glob('%04d-*.patch'%n)
        sp.run(['patch','-s','-p1','--fuzz=0','--forward','--batch','-i',patch],cwd=root,check=True)
    src=(P/'new/forest_final.cpp').read_text()
    for a,b in [('W=100, H=100','W=400, H=250'),('50*W+43, TREE=50*W+49, TARGET=50*W+64','125*W+193, TREE=125*W+199, TARGET=125*W+214'),
                ('FS1.w100.h100','FS1.w400.h250'),(r'width\":100,\"height\":100',r'width\":400,\"height\":250')]:
        if src.count(a)!=1:sys.exit('Unexpected fixture '+a)
        src=src.replace(a,b)
    src=src[:src.index('static void scale(){')]
    (root/'large.cpp').write_text(src)
    shutil.copyfile(P/'new/crash.cpp',root/'crash.cpp')
    cc=['g++','-std=c++20','-O2','-fno-fast-math','-ffp-contract=off','-pthread','-ISOURCE','crash.cpp','-o','run']
    sp.run(cc,cwd=root,check=True)
    log={'variant':'guard' if args.guard else 'a','build':cc,'source_sha256':hashlib.sha256(src.encode()).hexdigest(),'steps':[]}
    def invoke(phase,slot='store',want=0):
        t=time.monotonic();cmd=['./run',phase,slot]
        p=sp.run(cmd,cwd=root,capture_output=True,text=True,timeout=300)
        log['steps'].append(dict(cmd=cmd,expected=want,actual=p.returncode,wall_s=time.monotonic()-t))
        with (d/'run.log').open('a') as f:f.write(' '.join(cmd)+'\n'+p.stdout+p.stderr)
        print(phase,slot,p.returncode,flush=True)
        if p.returncode!=want:sys.exit('Check run.log')
    invoke('save')
    for z in ('open','cut'):
        invoke('interrupt','store/'+z,86);invoke('recover','store/'+z)
    invoke('resume')
    for z in ('open','cut'):
        dest=d/(z+'.json');shutil.copyfile(root/'store'/z/'trace.json',dest)
        x=json.loads(dest.read_bytes())
        if not (x['width']*x['height']==100000==len(x['first_ignition']) and x['state_equal'] and
                bool(x['east_ignited'])==(z=='open') and x['cut']==(z=='cut')):sys.exit('trace mismatch')
    log['max_child_rss_KiB_including_compiler']=resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss
    (d/'commands.json').write_text(json.dumps(log,indent=2)+'\n')
