from kb import *
import argparse,shutil,tempfile
def export(c,out,snapshot=False):
 out=Path(out);out.mkdir(exist_ok=True,parents=True)
 c.execute('BEGIN')
 try:
  if snapshot:
   target=out/'snapshot.sqlite'
   if target.exists():raise FileExistsError(target)
   with sqlite3.connect(target) as dst:c.backup(dst,pages=256)
   dst.close()
  counts={}
  for table in ('evidence','dependencies','sources','changes','conflicts','packages','references_used','tags'):
   n=0
   with (out/(table+'.jsonl')).open('wb') as f:
    for row in c.execute('SELECT * FROM '+table):
     v=dict(row)
     if 'data' in v:v['data']=json.loads(v['data'])
     f.write((dump(v)+'\n').encode());n+=1
   counts[table]=n
  for table in ('systems','defects','runes','performance'):
   with (out/(table+'.csv')).open('w',encoding='utf-8',newline='') as f:
    w=csv.writer(f);rows=c.execute('SELECT id,title,data,path,rev,sha,proof,validity FROM '+table+' ORDER BY id')
    w.writerow([r[0] for r in rows.description])
    for row in rows:w.writerow([("'"+v if isinstance(v,str) and v.startswith(('=','@','+','-')) else v) for v in row])
  (out/'INDEX.json').write_text(dump(dict(counts=counts,baseline=get(c,'baseline'),schema=2)),encoding='utf8')
  return counts
 finally:c.rollback()
if __name__=='__main__':
 a=argparse.ArgumentParser();a.add_argument('--db',type=Path,default=DB);a.add_argument('--out',default='exports');a.add_argument('--snapshot',action='store_true')
 x=a.parse_args();print(dump(export(connect(x.db),x.out,x.snapshot)))
