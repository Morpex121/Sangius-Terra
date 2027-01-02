"""Index one mirror and optionally a local-only, curated text tree."""
from register import *
import argparse,time,collections
EXT=set('md txt tsv csv json jsonl cpp h hpp inl py patch sql yaml yml rst html log ini toml diff ps1 sh cs usf ush'.split())
SPECIAL=['manifests/INTEGRATION-STATUS.json','manifests/SYSTEMS.json','manifests/CONTROL.json','knowledge/curated.json','knowledge/imp2-import.json','knowledge/ce1-import.json','knowledge/kb3-curation.json']
def paths(root,prefix,stats,skip):
 for top,dirs,files in os.walk(root,onerror=lambda e: (_ for _ in ()).throw(e)):
  dirs[:]=sorted(d for d in dirs if not d.startswith('.') and d not in ('__pycache__','TerraKnowledge','node_modules','Binaries','Intermediate','DerivedDataCache','Saved') and not (Path(top)/d).is_symlink())
  for n in sorted(files):
   p=Path(top)/n;rel=prefix+p.relative_to(root).as_posix()
   if rel in SPECIAL:continue
   if p.suffix[1:].lower() not in EXT or p.is_symlink() or p.stat().st_size>4*1024*1024 or rel in ('manifests/PROVENANCE.csv','tools/validation/results/secret-scan.json') or re.search(r'(?i)password|credential|\.env\b|private.key',rel):
    skip[rel]='non-text / excluded / larger than 4 MiB';continue
   yield rel,p
def run(root,db=DB,extra=None,revision=None):
 start=time.monotonic();root=Path(root).resolve()
 if not root.is_dir() or (extra and not Path(extra).is_dir()):raise ValueError('input tree unavailable')
 rev=revision or json.loads(read(root/'manifests/SOURCE-BASELINE.json'))['production_commit']
 c=connect(db,True);stats=collections.Counter();skip={}
 from contextlib import closing
 with closing(c),tx(c):
  setmeta(c,'baseline',rev)
  active={r[0]:(r[1],r[2],r[3]) for r in c.execute("SELECT path,sid,sha,rev FROM sources WHERE active=1 AND origin IN ('mirror','local')")}
  if not extra and any(p.startswith('local/') for p in active):raise ValueError('provide the same --extra tree to avoid accidental removal')
  alias=Path(extra)/'git/aliases.json' if extra else None
  aliases=json.loads(read(alias)) if alias and alias.is_file() else {}
  def ingest(p,f):
   if p=='local/git/aliases.json':return
   if p.startswith('local/') and p[6:] in aliases:
    q='/'.join(part for part in aliases[p[6:]].split('/') if part!='.')
    if any(v in ('','..','.') for v in q.split('/')) or '\\' in q:raise ValueError('bad alias')
    p='local/'+q
   raw=f.read_bytes()
   if b'\0' in raw[:512] and not raw.startswith((b'\xff\xfe',b'\xfe\xff')):skip[p]='binary';return
   origin='local' if p.startswith('local/') else 'mirror'
   old=active.pop(p,None);h=sha(raw)
   if old and old[1:]==(h,rev):stats['unchanged']+=1;return
   sid,fresh=source(c,p,raw,rev,origin)
   stats['changed' if old else 'added']+=1
   if fresh:
    text=decode(raw)
    process(c,sid,p,text,origin)
    if p in SPECIAL or p=='knowledge/history.jsonl':register(c,sid,p,text)
  for tree,pref in [(root,''),(Path(extra) if extra else None,'local/')]:
   if tree:
    for p,f in paths(tree,pref,stats,skip):ingest(p,f)
  for p in SPECIAL:
   if (root/p).is_file():ingest(p,root/p)
  for p,(sid,_,_) in active.items():
   retire(c,sid);stats['removed']+=1
   c.execute("INSERT INTO changes(path,prior,action,stamp) VALUES(?,?,'remove',?)",(p,sid,now()))
  has_kb3=(root/'knowledge/ce1-import.json').is_file() or (root/'knowledge/kb3-curation.json').is_file()
  setmeta(c,'kb_version','3' if has_kb3 else '2')
  if (root/'knowledge/ce1-import.json').is_file():
   try:
    ce1=json.loads((root/'knowledge/ce1-import.json').read_text(encoding='utf-8'))
    for k in ('source_commit','mirror_commit','production_baseline','kb2_commit'):
     if ce1.get(k):setmeta(c,'ce1_'+k,ce1[k])
   except (ValueError,OSError):pass
  setmeta(c,'excluded',dump(skip))
  stats['seconds']=round(time.monotonic()-start,3)
 return dict(stats)
def main():
 a=argparse.ArgumentParser(description=__doc__)
 a.add_argument('--root',type=Path,default=ROOT);a.add_argument('--db',type=Path,default=DB)
 a.add_argument('--extra',type=Path);a.add_argument('--revision')
 print(dump(run(**vars(a.parse_args()))))
if __name__=='__main__':main()
