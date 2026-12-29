import json,sys,subprocess as sp,hashlib
from pathlib import Path
if not __debug__: raise RuntimeError('checks required')
root=Path(sys.argv[1]).resolve()
run=root/sys.argv[2]
assert run.parent==root and run.name.startswith('run-')
run.mkdir()
exe=root/'build/Release/authority.exe'
art=root/'pin/tests'
fixtures=art/'effective/fixtures/valid'
results=[]
def record(args,rc,text):
    results.append(dict(args=list(map(str,args)),exit=rc,stdout=text))
    (run/'calls.json').write_text(json.dumps(results,indent=2),encoding='utf8')
def invoke(*a,rc=0,contains=''):
    p=sp.run([exe,*a],capture_output=True,text=True,timeout=25)
    record(p.args,p.returncode,p.stdout+p.stderr)
    assert p.returncode==rc and contains in p.stdout,(p.args,p.returncode,p.stdout,p.stderr)
    return p.stdout
def commit(path,index,rc=0):
    name=['genesis_source_v11','cut_tombstone_v11'][index]
    return invoke('commit',path,fixtures/(name+'.json'),str(index),rc=rc)
def interleave(op,name,seed,action,rc,match):
    path=run/name
    if seed:commit(path,0)
    if seed==2:commit(path,1)
    with sp.Popen([exe,op,path],stdin=sp.PIPE,stdout=sp.PIPE,stderr=sp.STDOUT,text=True) as p:
        first=p.stdout.readline()
        assert first.startswith('BEFORE '),first
        if op in ('hold','publish'):first+=p.stdout.readline()
        action(path)
        out=first+p.communicate('close\n' if op in ('hold','publish') else 'continue\n',timeout=20)[0]
        record(p.args,p.returncode,out)
        assert p.returncode==rc and match in out,(op,p.returncode,out)
        print(name,out.splitlines()[-1],flush=True)
def corrupt(path):
    head=path/'L_TerraLab/TerraLab/HEAD'
    assert head.is_file() and run in head.resolve().parents
    head.write_bytes(b'{')
def preserve_then_replace(path,with_genesis):
    # The only move is a newly created probe's store. Preserve every generation.
    assert path.resolve().parent==run and not path.is_symlink()
    path.rename(path.with_name(path.name+'-preserved'))
    if with_genesis:commit(path,0)
def different_genesis(path):
    preserve_then_replace(path,False)
    invoke('commit',path,fixtures/'genesis_generator_applicable_v11.json','0')
def check_publish_lock(path):
    invoke('commit',path,fixtures/'cut_tombstone_v11.json','1',rc=3,contains='LOCK_BUSY')
interleave('legacy','legacy',False,lambda p:commit(p,0),6,'LEGACY_WOULD_BOOTSTRAP current=1')
interleave('pause','fresh',False,lambda p:commit(p,0),0,'RESTORE revision=1')
interleave('pause','advanced',True,lambda p:commit(p,1),0,'RESTORE revision=2 tombstones=1')
interleave('hold','owner',True,lambda p:invoke('read',p,rc=2,contains='SESSION_LOCK_BUSY'),0,'RESTORE revision=1')
invoke('read',run/'owner',contains='RESTORE revision=1')
interleave('pause','corrupt',True,corrupt,2,'HEAD_CORRUPT')
interleave('pause','lost',True,lambda p:preserve_then_replace(p,False),2,'ACTIVATION_HISTORY_LOST')
interleave('pause','rewind',2,lambda p:preserve_then_replace(p,True),2,'ACTIVATION_REVISION_CONFLICT')
interleave('pause','forked',True,different_genesis,2,'ACTIVATION_REVISION_CONFLICT')
interleave('publish','publish',True,check_publish_lock,0,'RESTORE revision=1')
commit(run/'publish',1)
invoke('read',run/'empty',contains='EMPTY_UNDER_LOCK')
assert invoke('read',run/'advanced')==invoke('read',run/'advanced')
commit(run/'advanced',0,rc=3)
invoke('read',run/'advanced',contains='RESTORE revision=2 tombstones=1')
for suite in ['artifacts','r1-suite','r2-suite']:
    cmd=[exe.with_name('regression.exe'),'--'+suite,art,'--sandbox',run/suite,'--report',run/(suite+'.json')]
    p=sp.run(cmd,capture_output=True,timeout=180)
    report=p.stdout.decode('utf8','replace')+p.stderr.decode('utf8','replace')
    record(cmd,p.returncode,report)
    print(report.splitlines()[-1],flush=True)
    assert p.returncode==0,report[-600:]
print('storage probes complete',hashlib.sha256(exe.read_bytes()).hexdigest())
