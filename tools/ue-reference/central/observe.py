"""Only R2 test artifacts and SAR synthetic validation. Never opens a user save."""
import hashlib,json,sys,copy,subprocess
from pathlib import Path
if not __debug__: raise RuntimeError('checks required')
root=Path(sys.argv[1]).resolve()
out=Path(__file__).resolve().parents[2]/'Game/Saved/Central'
sar=root/'sar-exact'
assert subprocess.check_output(['git','rev-parse','HEAD'],cwd=sar).strip()==b'2da7c2167df124ee42071fdf8fc063f32f5c5c40'
assert not subprocess.check_output(['git','diff','--name-only','HEAD','--','Core/python','Data/IntegrationReady'],cwd=sar)
sys.path.insert(0,str(sar/'Core/python'))
from sar.integration_ready.proposal_api import ProposalGateway
trace=json.loads((sar/'Data/IntegrationReady/observe_only_shadow_traces.json').read_bytes())
pins=['1544099f829ad4687d59516a3c581205f828e8d6a55ecc35cd6db87f0ab4f941',
      '0b1c5722a960035435449d93881e4cab3ce2a81dc2ed2f2f7896f169d1e19e8d']
def digest(raw):return hashlib.sha256(raw).hexdigest()
raws=[]
for i,pin in enumerate(pins,1):
    path,=(root/'scratch-artifacts').glob(f't01-*/L_TerraLab/TerraLab/gen-e1-r{i}-*.wms')
    assert path.stat().st_size<4194304
    raw=path.read_bytes()
    assert digest(raw)==pin
    raws.append(raw)
am=(root/'am-tests.json').read_bytes()
tests=json.loads(am)['tests']
assert all(t['pass'] for t in tests.values())
assert tests['T1_policy_refusals_gap_boundary_invalid']['details']['state_unchanged']
assert tests['T7_local_cfl_limits_and_work_budget']['details']['budget_atomic_status']=='CFL_WORK_EXHAUSTED'
assert json.loads((root/'spf.json').read_bytes())['all_pass']
doc=json.loads(raws[1])
world,zone=doc['world_id'],doc['zone_id']
region=dict(epoch='epoch-'+str(doc['epoch']),generation=1,revision=doc['transaction']['revision'],virgin=False)
context=dict(world_id=world,epoch=region['epoch'],wms_available=True,regions={zone:region},protected_resources=['collision'])
gateway=ProposalGateway(context)
decisions=[]
for target,bad in [('WMS','evict'),('SPF_AM','change_physical_tolerance')]:
    p=copy.deepcopy(next(t['proposal'] for t in trace['steps'] if t['proposal']['target']==target))
    p['scope']=dict(world_id=world,region_id=zone,epoch=region['epoch'],generation=1,revision=region['revision'])
    p['cost_estimate']=[dict(dimension='RAM',unit='MiB',value=None,status='UNKNOWN',source='synthetic.test')]
    p['constraints']=['read_only']
    for blocked in (False,True):
        if blocked:
            p['proposal_id']+='_blocked'
            p['constraints'].append(bad)
        d=gateway.submit(p,1000)
        assert not any(d[k] for k in ('automatic_actuator','applied','side_effects','credits_resource')),d
        assert d['status']==('REJECTED' if blocked else 'ACCEPTED_OBSERVE_ONLY'),d
        if blocked: assert d['reason']=='UNSAFE_CONSTRAINT_DENIED' and not d['subsystem_validated'],d
        decisions.append(d)
assert context==gateway.context and am==(root/'am-tests.json').read_bytes()
out.mkdir(parents=True,exist_ok=True)
for i,raw in enumerate(raws,1):(out/f'R2-{i}.wms').write_bytes(raw)
print(json.dumps(dict(scope='OFFLINE_TEST_ONLY',wms=pins,am_sha=digest(am),decisions=decisions),indent=2))
