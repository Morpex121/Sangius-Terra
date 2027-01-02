"""Import inert data. No extraction to disk. A patch is never applied."""
from kb import *
import zipfile,stat,argparse,unicodedata,struct
MAX=32*1024*1024
KINDS={'claims','statuses','tests','performance','defects','decisions','tasks','contracts','systems','patches','experiments','results','proposals'}
def pairs(ps):
 d={}
 for k,v in ps:
  if k in d:raise ValueError('duplicate JSON key')
  d[k]=v
 return d
def parse(b):return json.loads(b.decode('utf-8-sig'),object_pairs_hook=pairs,parse_constant=lambda x:(_ for _ in ()).throw(ValueError(x)))
def entries(path):
 p=Path(path)
 if not p.is_file() or p.is_symlink() or p.stat().st_size>MAX:raise ValueError('input size or type')
 if p.suffix.lower()!='.zip':
  yield safe_path(p.name),p.read_bytes();return
 with p.open('rb') as f:
  f.seek(max(0,p.stat().st_size-65558));buf=f.read()
  e=buf.rfind(b'PK\x05\x06')
  if e<0 or e+22>len(buf):raise ValueError('missing central directory')
  _,disk,start,count,n,size,pos,cm=struct.unpack_from('<4s4H2LH',buf,e)
  if disk or start or count!=n or n>512 or size>1024*1024 or e+22+cm!=len(buf):raise ValueError('zip limits')
 total=0;names=set()
 with zipfile.ZipFile(p) as z:
  if len(z.infolist())!=n:raise ValueError('entry count')
  for i in z.infolist():
   if i.orig_filename!=i.filename:raise ValueError('ambiguous name')
   name=safe_path(i.filename.removesuffix('/'));key=unicodedata.normalize('NFKC',name).casefold();safe_path(key)
   if key in names or i.flag_bits&1 or stat.S_IFMT(i.external_attr>>16) not in (0,stat.S_IFREG,stat.S_IFDIR):raise ValueError('duplicate, link or encrypted member')
   names.add(key)
   if i.is_dir():continue
   total+=i.file_size
   if i.file_size>8*1024*1024 or total>MAX or i.file_size>max(i.compress_size*200,65536) or i.compress_type not in (0,8):raise ValueError('decompression limit')
   with z.open(i) as f:b=f.read(i.file_size+1)
   if len(b)!=i.file_size:raise ValueError('truncated member')
   yield name,b
def ingest(c,path,interrupt=None):
 index={};meta=None;sums={}
 for p,b in entries(path):
  index[p]=sha(b)
  if p.lower()=='delta.json' or (p.lower().endswith('.json') and len(index)==1 and Path(path).suffix.lower()=='.json'):
   d=parse(b)
   if p.lower()=='delta.json' or isinstance(d,dict) and all(k in d for k in ('baseline','agent','items')):meta=d
  if p=='SHA256SUMS':
   for l in b.decode().splitlines():
    h,n=l.split('  ',1);safe_path(n)
    if n in sums:raise ValueError('duplicate hash')
    sums[n]=h
 if not index or any(index.get(n)!=h for n,h in sums.items()):raise ValueError('invalid digests')
 digest=sha(dump(index).encode())
 if meta is not None:
  if not isinstance(meta,dict) or not isinstance(meta.get('agent'),str) or not isinstance(meta.get('baseline'),str) or meta.get('schema')!=1 or not re.fullmatch('[a-zA-Z0-9._-]{1,60}',str(meta.get('agent',''))) or not re.fullmatch('[0-9a-f]{40}',str(meta.get('baseline',''))):raise ValueError('invalid delta header')
  if not isinstance(meta.get('items'),list) or len(meta['items'])>2000:raise ValueError('invalid delta items')
 else:meta={'agent':'unattributed','baseline':'unknown','items':[]}
 agent=meta['agent'];rev=meta['baseline'];conflicts=0
 with tx(c):
  if c.execute('SELECT 1 FROM packages WHERE digest=?',(digest,)).fetchone():return {'duplicate':True,'digest':digest}
  c.execute('INSERT INTO packages VALUES(?,?,?,?)',(digest,agent,rev,now()))
  sids={};prefix='packages/'+digest+'/'
  for p,b in entries(path):
   if sha(b)!=index.get(p):raise ValueError('package changed during import')
   sid=source(c,prefix+p,b,rev,'agent')[0];sids[p]=sid
   typ='patches' if p.lower().endswith(('.patch','.diff')) else 'documents'
   fact(c,sid,'artifact:'+digest+':'+p,typ,p,dict(agent=agent,baseline=rev),proof='agent',trust='unverified')
   if p.lower().endswith(('.csv','.tsv','.json','.jsonl','.md','.txt','.log')) and re.search(r'(?:test|result|report|metrics|benchmark)',p,re.I):
    cat='performance' if re.search(r'metrics|benchmark',p,re.I) else 'tests'
    fact(c,sid,'submission:'+digest+':'+p,cat,p,dict(agent=agent,actual='UNVERIFIED',raw=p),proof='agent',trust='unverified')
   if interrupt:interrupt()
  if set(sids)!=set(index):raise ValueError('package changed')
  for i,r in enumerate(meta['items']):
   key=r['id'];kind=r['kind'];data=r['data'];ss=r['systems'];pr=r['provenance']
   if not isinstance(key,str) or not re.fullmatch(r'[\w.:/-]{1,180}',key) or kind not in KINDS or not isinstance(data,dict) or not isinstance(ss,list) or not all(isinstance(s,str) and len(s)<80 for s in ss):raise ValueError('invalid item')
   if not isinstance(pr,dict) or not pr.get('section') or not isinstance(pr['section'],str) or index.get(pr['path'])!=pr.get('sha256') or not pr.get('sha256'):raise ValueError('missing provenance')
   sid=sids[pr['path']];title=str(r.get('title',key))
   earlier=c.execute("""SELECT f.fid,f.data,f.kind FROM facts f JOIN sources s USING(sid) WHERE s.active AND f.id=?""",(key,)).fetchall()
   fid=fact(c,sid,key,kind,title,data,ss,'items/'+str(i)+' '+pr['section'],proof='agent',trust='unverified')
   for other,prior,cat in earlier:
    if prior==dump(data) and cat==kind:continue
    cid='conflict:'+sha((key+str(other)+'/'+str(fid)).encode())[:20]
    c.execute('INSERT INTO conflicts(id,subject,left_fid,right_fid) VALUES(?,?,?,?)',(cid,key,other,fid))
    edge(c,sid,'fid:'+str(fid),'CONFLICTS_WITH','fid:'+str(other),'confirmed')
    fact(c,sid,'resolve:'+cid,'tasks','Review '+key,dict(goal='Reconcile source versions; owner review for disputed contracts',versions=[other,fid],status='open'),ss,cid,proof='conflict',trust='open',scope='historical')
    conflicts+=1
 return dict(digest=digest,items=len(meta['items']),conflicts=conflicts,stale=rev!=get(c,'baseline'))
if __name__=='__main__':
 a=argparse.ArgumentParser(description=__doc__);a.add_argument('package');a.add_argument('--db',type=Path,default=DB);o=a.parse_args()
 try:print(dump(ingest(connect(o.db,True),o.package)))
 except (ValueError,TypeError,KeyError,OSError,zipfile.BadZipFile,RuntimeError,sqlite3.Error,zlib.error) as e:sys.exit('Rejected: '+str(e))
