"""Independent check of the editor logs, runtime traces and git tree if supplied."""
from kb import *
import subprocess,argparse
def audit(c,repo=None):
 def check(ok,msg):
  if not ok:raise ValueError(msg)
 def raw(p):
  r=c.execute('SELECT sid FROM sources WHERE path=? AND active=1',(p,)).fetchone()
  return payload(c,r[0]) if r else None
 ctl=json.loads(raw('manifests/CONTROL.json'));rev=get(c,'baseline')
 check(rev==ctl['production_commit'],'wrong baseline')
 result={'baseline':rev,'raw_logs':'NOT_AVAILABLE','git':'NOT_AVAILABLE'}
 if repo:
  def git(*args):return subprocess.check_output(['git',*args],cwd=repo)
  check(git('rev-parse',rev+'^{commit}').decode().strip()==rev,'git revision')
  objects={p[5:]:a.split()[2] for a,p in (x.split('\t',1) for x in git('ls-tree','-rz',rev,'Game/Source').decode().rstrip('\0').split('\0'))}
  count=0
  for r in c.execute("SELECT sid,path FROM sources WHERE active=1 AND path LIKE 'project/Source/%'"):
   b=payload(c,r['sid'])
   check(objects.get(r['path'][8:])==hashlib.sha1(b'blob '+str(len(b)).encode()+b'\0'+b).hexdigest(),r['path'])
   count+=1
  result['git']=dict(matched=count,total=len(objects),revision=rev)
 if raw('local/raw/114939/index.json'):
  data={}
  for n,x in ctl['raw'].items():
   path=n.replace('/report/','/') if n.startswith('WorldProbe') else '114939/'+n.split('/')[-1]
   b=raw('local/raw/'+path)
   check(b and sha(b)==x['sha256'] and len(b)==x['bytes'],n);data[n]=b.decode('utf-8-sig',errors='replace')
  run=ctl['automation_run'];stamp=run[4:]
  check('Result: Succeeded' in data['build-'+stamp+'.log'],'editor build')
  ts=json.loads(data[run+'/index.json'])['tests']
  check(len(ts)==79 and {t['fullTestPath'] for t in ts}==set(ctl['automation']) and all(t['state']=='Success' and t['errors']==0 for t in ts),'automation')
  check(ctl['K5'] in data['Tests-'+stamp+'.log'],'K5')
  for key,w in ctl['world'].items():
   a=data[w['log']];folder=w['log'].split('/')[0]
   test=json.loads(data[folder+'/report/index.json'])['tests'][0]
   check(test['state']=='Success' and test['fullTestPath']==w['test'],'game scenario')
   check(all(v in a for v in ['t.MaxFPS = "30"','RTX 3060 Laptop',w['cpu'],'WORLD_COMMIT revision=1','-TerraArsCellCollect','-RenderOffScreen']+w['transitions']),key)
   check(('-TerraDebtBudget' in a)==w['TerraDebtBudget'],'variant')
   series=list(csv.DictReader(io.StringIO(data[folder+'/TerraProfile.csv'])))
   check(len(series)==720 and all(float(x['backlog_s'])>=0 for x in series),'frames')
   for k in ('backlog_s','save_ms','live','ars_visible'):check(max(float(x[k]) for x in series)==w[k]['max'],key+' '+k)
  result['raw_logs']=dict(build='Succeeded',automation=len(ts),profiles=len(ctl['world']),checked=len(data))
 return result
if __name__=='__main__':
 a=argparse.ArgumentParser(description=__doc__);a.add_argument('--repo');a.add_argument('--db',type=Path,default=DB)
 o=a.parse_args();print(dump(audit(connect(o.db),o.repo)))
