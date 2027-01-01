#!/usr/bin/env python3
"""Replay in a fresh Linux/WSL scratch. No git, downloads or installed binaries from the handoff."""
import argparse, csv, hashlib, json, os, re, shutil, subprocess as sp, sys, tempfile
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
P=Path(__file__).resolve().parent
ap=argparse.ArgumentParser(description=__doc__)
ap.add_argument('--out',required=True,type=Path,help='new output directory')
ap.add_argument('--jobs',type=int,choices=[1,2,3,4],default=1)
ap.add_argument('--group',choices=['all','core','new','smoke','more'],default='all')
ap.add_argument('--avx2',action='store_true',help='Only on an AVX2-capable host. Also execute SPH SIMD case.')
ap.add_argument('--strict',action='store_true',help='Nonzero if any case exhibits a defect, mutant or contract gap, even if expected.')
args=ap.parse_args()
out=args.out.resolve()
if out.is_relative_to(P): sys.exit('Use a NEW path outside LAB')
out.mkdir(parents=True,exist_ok=False)
if not __debug__: sys.exit('Do not use python -O')
cv=Path('project/Source/Game/AM/Convergence')
versions={'base':[], 'fixed':[1,2,3,4], 'q2':[1,2,3,4,5], 'a':[1,2,3,4,5,6], 'b':[1,2,3,4,5,7],'m24':[1,2,3,4,5],'m25':[1,2,3,4,5], 'guard':[1,2,3,4,5,6,'storage-guard']}
uct=['44d5a338819fa01255d30940b5667cdec42fa15ec3832de709784bd3842f7247','171069770722069b20332f0d8687dfaa18461e96ee1017bcae231504bc072dd0','bbf6246b49c905958f014d00190e5d63604aad3ada0681dfc880c08fcea02eff','b1ffef923b77f79b697949901d8b830550756849a654675c19100ca4163969b1','6d8b220d0c51d0130fc3d1c7c7862892db268f6d3f77f9d1a253ae3cbcd2a99e']
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def setup():
    inv={}
    for i,(tag,nums) in enumerate(versions.items()):
        tree=tmp/tag
        shutil.copytree(P/'common',tree)
        for n in nums:
            if isinstance(n,str): patch=P/'experimental'/(n+'.patch')
            else: patch,=(P/'patches').glob('%04d-*.patch'%n)
            sp.run(['patch','-s','-p1','--fuzz=0','--batch','--forward','-i',patch],cwd=tree,check=True)
        if tag in ('m24','m25'):
            p=tree/'SOURCE/matter_transfer.hpp';s=p.read_text()
            key='    if (std::abs(a.'+('mass_kg - b.mass_kg) > rel_tol * std::max(1.0, a.mass_kg)) {' if tag=='m24' else 'charge_C - b.charge_C) > rel_tol * std::max(1.0, std::abs(a.charge_C))) {')
            assert s.count(key)==1
            p.write_text(s.replace(key,'    if (false) {'))
        assert sha(tree/cv/'uct.hpp')==uct[3 if tag=='guard' else i if i<5 else 2],tag
        inv[tag]={'patches':nums,'mutant':tag if tag.startswith('m') else None,'files':{str(f.relative_to(tree)):sha(f) for f in sorted(tree.rglob('*')) if f.is_file()}}
    (out/'trees.json').write_text(json.dumps(inv,indent=2)+'\n')
def run(job):
    v,n=job; root=tmp/v
    tag=v+'-'+n;work=tmp/('build-'+tag);work.mkdir()
    d=out/tag; d.mkdir()
    log=d/'run.log'
    calls=[]
    def invoke(cmd,cwd=work,stdout=None,timeout=240):
        cmd=[str(x) for x in cmd]
        cp=sp.run(cmd,cwd=cwd,stdout=sp.PIPE,stderr=sp.PIPE,timeout=timeout)
        calls.append({'cmd':[x.replace(str(tmp),'<tmp>').replace(str(P),'<LAB>').replace(str(out),'<out>') for x in cmd],'cwd':str(cwd).replace(str(tmp),'<tmp>').replace(str(P),'<LAB>'),'exit':cp.returncode})
        (d/'commands.json').write_text(json.dumps(calls,indent=2)+'\n')
        with log.open('ab') as f:
            if stdout: stdout.write_bytes(cp.stdout)
            else:f.write(cp.stdout)
            f.write(cp.stderr)
        return cp.returncode
    exp=0;must=''
    cpp=[];exe=work/'run'
    inc=[root/'SOURCE',root/cv,P/'stage09/SOURCE/include',P/'stage08/SOURCE/cpp']
    std='c++17' if n in ('runes','character') else 'c++20'
    if n=='runes': cpp=[P/'stage08/TESTS/test_main.cpp']
    elif n=='character': cpp=sorted((P/'stage09/SOURCE/src').glob('*.cpp'))
    elif n in ('composition10','chaos10'):cpp=[root/'SCENARIOS'/(n+'.cpp')]
    elif n.endswith('_tests'):cpp=[root/'TESTS'/(n+'.cpp')]
    elif re.fullmatch(r'r\d\d',n):
        f,=(P/'probes').glob(n+'_*.cpp');cpp=[f]
    else:
        cpp=[P/'new'/(n+'.cpp')]
        if n=='bridge':cpp+=[P/'stage09/SOURCE/src/si.cpp']
    # Isolate test-only fixed /tmp filenames per case, including child processes.
    for i,source in enumerate(cpp):
        orig=source.read_text()
        local=orig.replace('"/tmp/', '"./').replace('"/tmp"', '"."')
        if local!=orig:
            cpp[i]=work/source.name
            cpp[i].write_text(local)
            inc.append(source.parent)
    flags={'r10':['-DUCT_R04_KE_CHANNELS'],'r11':['-DUCT_R04_DECLARED_WORK']}.get(n,[])
    if n=='sph_cl001_tests' and args.avx2: flags+=['-mavx2']
    cmd=['g++',*flags,'-std='+std,'-O2','-ffp-contract=off','-fno-fast-math','-pthread',*['-I'+str(i) for i in inc],*cpp,'-o',exe]
    rc=invoke(cmd)
    if rc: return [tag,'BUILD_ERROR',rc,'','NO_RESULT']
    if n=='runes':
        rc=invoke([exe,d],cwd=P/'stage08');must='SUMMARY pass=37 fail=0'
    elif n=='character':
        rc=invoke([exe,'all'],stdout=d/'raw.json')
        if not rc: rc=invoke([sys.executable,'-I',P/'stage09/TESTS/oracle.py',d/'raw.json'])
        must='TOTAL PASS=437 FAIL=0'
    elif n=='forest_final':
        for mode in ('save','resume','scale'):
            rc=invoke([exe,mode,'slot'])
            if rc:break
        if not rc:
            for z in ('open','cut'):shutil.copyfile(work/'slot'/z/'trace.json',d/(z+'.json'))
        must='equivalent_ticks=64'
    elif n in ('persist_tests','world_tests','composition10'):
        t='composition' if n=='composition10' else n.split('_')[0]
        dest='data.json.oracle' if n=='composition10' else 'cases'
        rc=invoke([exe,'data.json',dest])
        if not rc:rc=invoke([sys.executable,'-I',root/'TESTS'/(t+'_oracle.py'),dest,'oracle.json'])
        for f in ('data.json','oracle.json'):
            if (work/f).exists():shutil.copyfile(work/f,d/f)
    elif n in ('time_tests','multiphysics_tests','k4_time_transaction_tests','perf_active_tests','sph_cl001_tests'):
        inp=d/'inputs.json'
        rc=invoke([exe,d/'data.json',*([''] if n=='time_tests' else []),inp])
        if n=='multiphysics_tests' and not rc:
            rc=invoke([sys.executable,'-I',root/'TESTS/multiphysics_oracle.py',inp,d/'oracle.json'])
    elif n=='chaos10' or n.endswith('_tests'):rc=invoke([exe,d/'data.json'])
    else:rc=invoke([exe])
    body=log.read_text(errors='replace')
    status="CLEAN";expected_ids=None
    def mark(total,failed=0):return 'TOTAL %d: PASS %d FAIL %d'%(total,total-failed,failed)
    counts={'r01':5,'r04':6,'r07':5,'r08':7,'r10':13,'r11':6,'r12':5,
        'rep_tests':8,'systems_tests':10,'multiphysics_tests':20,'tx_tests':12,'concurrency_tests':10,'k4_time_transaction_tests':2,
        'channels_tests':10,'journal_tests':14,'perf_active_tests':20,'time_tests':25,'gc2_tests':31,'contact_tests':20,
        'matter_tests':15,'exchange_tests':18,'k2a_tests':5,'persist_tests':21,'world_tests':29}
    if n in counts:must=mark(counts[n])
    if n=='sph_cl001_tests':
        must='TOTAL 18: PASS 18 FAIL 0 NOT_RUN 0' if args.avx2 else 'TOTAL 18: PASS 17 FAIL 0 NOT_RUN 1'
        if not args.avx2: status='PARTIAL_NO_AVX2'
    if n=='composition10':must='scenarios=25 fail=0'
    if n=='chaos10':must='checks=9 fail=0'
    if n=='reach10_tests':must='checks=13 fail=0'
    if (v,n)==('base','r01'):exp=1;must=mark(5,3);expected_ids=['R01a','R01b','R01c']
    if (v,n)==('base','r04'):must=mark(6,2);expected_ids=['R04e','R04f']
    if n=='r05':must='DEFECT_REPRODUCED' if v=='base' else 'verdict=GREEN'
    if n=='r02':must='equal_T=0 equal_hash=0' if v=='base' else 'equal_T=1 equal_hash=1'
    if n=='r03':must='verdict=DEFECT_REPRODUCED'
    if n in ('r16','r17'):must='TOTAL 2: FAIL 0'
    if v in ('m24','m25'):
        exp=1;must='TOTAL 2: FAIL 1';expected_ids=[n.upper()+('a' if v=='m24' else 'b')];status='MUTANT_DETECTED'
    if (v,n)==('b','k2a_tests'):exp=1;must=mark(5,1);expected_ids=['K2A-05'];status='INCOMPATIBLE'
    if v=='base' and n in ('r01','r02','r03','r04','r05'):status='BASELINE_DEFECT'
    if v=='base' and n=='reach10_tests':status='OLD_T05_ASSERTS_DEFECT'
    if n=='r02' and v=='q2':status='MERGE_ONLY_T_STATIC'
    totals={'storage':9,'rollover':1,'world':11,'contracts':7,'bridge':7,'wake':2}
    if n in totals:
        expected_ids=[] if v=='guard' else {'storage':['S04','S05','S06','S07','S08','S09'],'rollover':['D01'],
            'world':['W02','W04','W05','W06','W08','W09','W10'],'contracts':['C03','C04','C05']}.get(n,[])
        if expected_ids:exp=1;status='OPEN_RISK'
        must='NEW total=%d fail=%d'%(totals[n],len(expected_ids))
    ok=rc==exp and bool(must) and must in body
    ids=re.findall(r'^(?:\[FAIL\]|FAIL)\s+(\S+)',body,re.M)
    ok=ok and ids==(expected_ids or [])
    add={'composition10':'composition oracle: PASS 14 FAIL 0','persist_tests':'oracle: PASS 55 FAIL 0',
        'world_tests':'oracle: PASS 28 FAIL 0','multiphysics_tests':'oracle: PASS 25 FAIL 0'}
    if n in add: ok=ok and add[n] in body
    if n=='r02':
        hs=re.findall(r'Q2B perm=\d+ ok=1 .*?hash=(\w+)',body)
        ok=ok and len(hs)==6 and len(set(hs))==(6 if v=='base' else 1) and 'T_follows_U=0' in body
    if n=='r03':ok=ok and 'unbooked=50' in body and 'unbooked=12.5' in body
    if n=='r05':ok=ok and ('canonical_changed='+str(int(v=='base'))) in body
    if n=='forest_final':
        ok=ok and body.count('equivalent_ticks=64')==12 and body.count('full_state_equal=1 replay_blocked=1')==2
        ok=ok and 'RETURN cut=0 east=408 touched=834 target_t=55 ' in body and 'RETURN cut=1 east=0 touched=425 target_t=-1 ' in body
    state='MATCH' if ok else 'REVIEW'
    return [tag,state,rc,must,status if ok else 'UNEXPECTED']
core=[('base',n) for n in ('composition10','chaos10','reach10_tests','forest_final','runes','character','r01','r02','r03','r04','r05')]
core+=[('fixed',n) for n in ('r01','r04','r05','reach10_tests','time_tests','persist_tests','world_tests')]
core+=[('q2',n) for n in ('r02','r07','r08','r16','r17','matter_tests')]
core+=[('a',n) for n in ('composition10','chaos10','reach10_tests','r10','r12','k2a_tests','gc2_tests','contact_tests','exchange_tests','forest_final')]
core+=[('b',n) for n in ('r11','k2a_tests')]
core+=[(v,n) for v in ('m24','m25') for n in ('r16','r17')]
extra=[('a','storage'),('a','contracts'),('b','contracts'),('a','bridge'),('a','world'),('a','rollover')]+[('guard',n) for n in ('storage','rollover','persist_tests','forest_final','bridge','composition10','chaos10')]
smoke=[('a','forest_final'),('a','bridge'),('a','storage'),('a','contracts')]
more=[('a',n+'_tests') for n in ('rep','systems','multiphysics','tx','concurrency','k4_time_transaction','channels','journal','perf_active','sph_cl001','time')]+[('a','wake')]
smoke+=[('a','world'),('guard','storage'),('guard','rollover'),('a','wake')]
jobs={'core':core,'new':extra,'all':core+extra+more,'smoke':smoke,'more':more+[('a','r10'),('b','r11')]}[args.group]
def guard(job):
    try:return run(job)
    except Exception as e:return ['-'.join(job),'ERROR',-1,str(e),'NO_RESULT']
if __name__=='__main__':
    with tempfile.TemporaryDirectory(prefix='tl-cpu-',dir='/tmp') as td:
        tmp=Path(td)
        (out/'environment.txt').write_text(sp.check_output(['g++','--version']).decode().splitlines()[0]+'\n'+sys.version+'\n'+sys.platform+'\n')
        setup()
        with ThreadPoolExecutor(max_workers=args.jobs) as pool:
            rows=[]
            for row in pool.map(guard,jobs):
                print(*row,flush=True);rows.append(row)
        if args.group in ('all','more'):
            for name,cmd in [('time',['a-time_tests/inputs.json','time-oracle.json','a-k4_time_transaction_tests/inputs.json']),('perf',['a-perf_active_tests/inputs.json','a-sph_cl001_tests/inputs.json','perf-oracle.json'])]:
                cp=sp.run([sys.executable,'-I',P/'common/TESTS'/(name+'_oracle.py'),*cmd],cwd=out,capture_output=True)
                (out/(name+'-oracle.log')).write_bytes(cp.stdout+cp.stderr)
                req='oracle: PASS %d FAIL 0'%(46 if name=='time' else 31)
                ok=cp.returncode==0 and req.encode() in (cp.stdout+cp.stderr)
                row=[name+'-oracle','MATCH' if ok else 'REVIEW',cp.returncode,req,'CLEAN' if ok else 'UNEXPECTED']
                rows.append(row);print(*row)
        with (out/'index.csv').open('w',newline='') as f:
            w=csv.writer(f);w.writerow(['case','replay_not_acceptance','exit','required_log_fragment','observation']);w.writerows(rows)
        print('MATCH means the experiment replayed, INCLUDING known defects. Read logs and AUDIT.')
        sys.exit(int(any(r[1]!='MATCH' or (args.strict and r[4]!='CLEAN') for r in rows)))
