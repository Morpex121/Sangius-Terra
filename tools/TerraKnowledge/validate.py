from kb import *
import argparse,collections
def validate(c,strict=False,files=None):
 def require(b,why):
  if not b:raise ValueError(why)
 require(c.execute('pragma integrity_check').fetchone()[0]=='ok','sqlite integrity')
 require(not c.execute('pragma foreign_key_check').fetchone(),'foreign key')
 require(bool(get(c,'baseline')),'missing baseline')
 for r in c.execute('SELECT sha,body,bytes FROM blobs'):
  b=zlib.decompress(r['body'])
  require(len(b)==r['bytes'] and sha(b)==r['sha'],'bad blob '+r['sha'])
 for r in c.execute("SELECT id FROM facts WHERE section='' OR line<1 OR last<line OR proof='' OR trust=''"):
  raise ValueError('bad provenance '+r[0])
 if files:
  for p,h in c.execute("SELECT path,sha FROM sources WHERE origin='mirror' AND active=1"):
   require(sha((Path(files)/safe_path(p)).read_bytes())==h,'source drift '+p)
 stale=c.execute("SELECT count(*) FROM evidence WHERE validity LIKE 'stale-%'").fetchone()[0]
 kb3=get(c,'kb_version')=='3'
 if strict:
  require(not stale,'stale claims')
  require(c.execute('SELECT count(DISTINCT id) FROM runes').fetchone()[0]==44,'rune register')
  require(c.execute("SELECT count(*) FROM contracts WHERE id LIKE 'dispatch:%'").fetchone()[0]==44,'current dispatch')
  require(c.execute("SELECT count(*) FROM tests WHERE proof='ue-automation' AND validity='verified'").fetchone()[0]==79,'selected automation')
  require(c.execute("SELECT count(*) FROM performance WHERE proof='gpu-benchmark'").fetchone()[0]==2,'D3D profiles')
  require(c.execute("SELECT count(*) FROM systems WHERE origin='mirror'").fetchone()[0]==(79 if kb3 else 62),'61 runtime systems + K5 (+17 CE1 in KB3)')
  require(c.execute("SELECT count(*) FROM evidence WHERE proof='owner' AND validity='approved'").fetchone()[0]==17,'owner rules')
  if kb3:
   require(c.execute("SELECT count(*) FROM tests WHERE id LIKE 'ce1-editor-test:%'").fetchone()[0]==227,'CE1 editor test inventory')
   require(c.execute("SELECT count(*) FROM tests WHERE id LIKE 'ce1-client:%'").fetchone()[0]==39,'CE1 client scenario inventory')
   require(c.execute("SELECT count(*) FROM performance WHERE proof='ce1-evidence-csv'").fetchone()[0]==15,'CE1 profile inventory')
   require(c.execute("SELECT count(*) FROM facts WHERE id LIKE 'ce1-result:%'").fetchone()[0]==17,'CE1 result facts')
   require(c.execute("SELECT count(*) FROM conflicts").fetchone()[0]>=10,'KB2+CE1 conflicts preserved')
  r=next(c.execute("SELECT sid FROM sources WHERE path='manifests/CONTROL.json' AND active=1"))
  ctl=json.loads(payload(c,r[0]))
  for tag,val in ctl['world'].items():
   sid=c.execute('SELECT sid FROM sources WHERE path=? AND active=1',(val['profile'],)).fetchone()[0]
   rows=list(csv.DictReader(io.StringIO(payload(c,sid).decode())))
   require(len(rows)==720 and max(float(x['save_ms']) for x in rows)==val['save_ms']['max'] and max(float(x['backlog_s']) for x in rows)==val['backlog_s']['max'],'profile '+tag)
  for n,x in ctl['raw'].items():
   local='local/raw/'+(n.replace('/report/','/') if n.startswith('WorldProbe') else '114939/'+n.split('/')[-1])
   r=c.execute('SELECT sha FROM sources WHERE path=? AND active=1',(local,)).fetchone()
   if c.execute("SELECT 1 FROM sources WHERE active=1 AND path LIKE 'local/raw/%' LIMIT 1").fetchone():require(r and r[0]==x['sha256'],'raw evidence '+n)
 return dict(schema=2,baseline=get(c,'baseline'),search=get(c,'search'),stale=stale,counts=dict(c.execute("SELECT kind,count(*) FROM facts JOIN sources USING(sid) WHERE active=1 GROUP BY kind")),edges=c.execute('SELECT count(*) FROM dependencies').fetchone()[0],conflicts=c.execute('SELECT count(*) FROM conflicts').fetchone()[0])
if __name__=='__main__':
 a=argparse.ArgumentParser();a.add_argument('--db',type=Path,default=DB);a.add_argument('--strict',action='store_true');a.add_argument('--files')
 x=a.parse_args();print(dump(validate(connect(x.db),x.strict,x.files)))
