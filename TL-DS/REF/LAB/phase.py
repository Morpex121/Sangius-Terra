#!/usr/bin/env python3
"""Replay the Fehu thermal channel with A + storage-guard, in separate processes."""
from pathlib import Path
import tempfile,subprocess as sp,shutil,sys,argparse
P=Path(__file__).resolve().parent
ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--out',required=True,type=Path)
d=ap.parse_args().out.resolve()
if d.is_relative_to(P):sys.exit('Use a NEW path outside LAB')
d.mkdir(parents=True,exist_ok=False)
with tempfile.TemporaryDirectory(prefix='tl-heat-',dir='/tmp') as td:
    t=Path(td);shutil.copytree(P/'common',t,dirs_exist_ok=True)
    for n in range(1,7):
        p,=(P/'patches').glob('%04d-*.patch'%n)
        sp.run(['patch','-s','-p1','--fuzz=0','--forward','--batch','-i',p],cwd=t,check=True)
    sp.run(['patch','-s','-p1','--fuzz=0','--forward','--batch','-i',P/'experimental/storage-guard.patch'],cwd=t,check=True)
    sp.run(['g++','-std=c++20','-O2','-fno-fast-math','-ffp-contract=off','-pthread','-ISOURCE','-Iproject/Source/Game/AM/Convergence','-I'+str(P/'stage08/SOURCE/cpp'),P/'new/phase.cpp','-o','run'],cwd=t,check=True)
    with (d/'run.log').open('w') as f:
        for mode,count in [('save',4),('load',2)]:
            cp=sp.run(['./run',mode],cwd=t,capture_output=True,text=True,timeout=60)
            print(cp.stdout,end='');f.write('./run '+mode+'\n'+cp.stdout+cp.stderr)
            if cp.returncode or ('NEW total=%d fail=0'%count) not in cp.stdout:sys.exit('Check run.log')
