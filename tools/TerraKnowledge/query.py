from kb import *
import argparse
def find(c,text='',system=None,kind=None,symbol=None,evidence=None,commit=None,limit=15,include_stale=False,dependencies=False,**kw):
 if not 1<=limit<=500:raise ValueError('limit 1..500')
 if dependencies:
  target=system or symbol or text
  if not target:raise ValueError('give a system, symbol or path')
  return [dict(r) for r in c.execute('SELECT * FROM dependencies WHERE src=? OR dst=? ORDER BY confidence,src,dst LIMIT ?',(target,target,limit))]
 where=['1'];params=[]
 if not include_stale:where.append("validity NOT IN ('superseded','stale-source','stale-revision')")
 if system:where.append('fid IN (SELECT fid FROM tags WHERE system=?)');params.append(system.upper())
 if kind:where.append('kind=?');params.append(kind)
 if evidence and evidence!='all':where.append('proof=?');params.append(evidence)
 if symbol:where.append("kind='symbols' AND (title=? COLLATE NOCASE OR json_extract(data,'$.name')=? COLLATE NOCASE)");params.extend([symbol,symbol])
 if commit:where.append("((kind='commits' AND id LIKE ?) OR (kind NOT IN ('commits','branches') AND rev LIKE ? AND scope='baseline') OR json_extract(data,'$.source_commit') LIKE ?)");params.extend([commit+'%']*3)
 if text:
  where.append('(title LIKE ? OR id=? OR (kind NOT IN (\'documents\',\'symbols\') AND data LIKE ?))');params.extend(['%'+text+'%',text,'%'+text+'%'])
 base="SELECT id,kind,title,data,path,sha,rev,seen,section,line,last,proof,validity,fid FROM evidence WHERE "+' AND '.join(where)
 order=" ORDER BY CASE kind WHEN 'commits' THEN 0 WHEN 'systems' THEN 1 WHEN 'tasks' THEN 2 WHEN 'contracts' THEN 3 WHEN 'defects' THEN 4 WHEN 'performance' THEN 5 WHEN 'tests' THEN 6 WHEN 'symbols' THEN 8 ELSE 7 END, CASE validity WHEN 'verified' THEN 0 WHEN 'declared' THEN 1 WHEN 'candidate' THEN 5 ELSE 3 END,id,fid"
 rows=[]
 for r in c.execute(base+order+' LIMIT ?',params+[limit]):
  d=dict(r);d['data']=json.loads(d['data'])
  d['systems']=[t[0] for t in c.execute('SELECT system FROM tags WHERE fid=?',(r['fid'],))]
  if symbol:
   d['call_sites']=[dict(x) for x in c.execute("SELECT src,path,line,confidence FROM dependencies WHERE dst=? AND rel='CALLS' LIMIT 20",(d['title'],))]
   d['related_tests']=[x[0] for x in c.execute("SELECT DISTINCT title FROM tests JOIN tags USING(fid) WHERE system IN (SELECT system FROM tags WHERE fid=?) LIMIT 10",(r['fid'],))]
  rows.append(d)
 if text and len(rows)<limit and not (kind or symbol or evidence or commit):
  words=re.findall(r'\w+',text)
  if not words:return rows
  wh='';args=[]
  if system:wh=' AND s.sid IN (SELECT f.sid FROM facts f JOIN tags t USING(fid) WHERE t.system=?)';args=[system.upper()]
  if get(c,'search')=='fts5':
   sql="""SELECT s.path,s.rev,s.sha,s.origin,s.seen,snippet(search,-1,'[',']',' … ',22) excerpt FROM search JOIN sources s ON s.sid=search.rowid WHERE search MATCH ? AND s.active"""+wh+' ORDER BY rank LIMIT ?'
   arg=' AND '.join('"'+w+'"' for w in words[:16])
  else:
   sql="SELECT s.path,s.rev,s.sha,s.origin,s.seen,substr(body,1,400) excerpt FROM search JOIN sources s ON s.sid=search.rowid WHERE body LIKE ? AND s.active"+wh+' LIMIT ?'
   arg='%'+text+'%'
  for r in c.execute(sql,[arg,*args,limit-len(rows)]):rows.append(dict(r,kind='text'))
 return rows
def main():
 a=argparse.ArgumentParser();a.add_argument('text',nargs='?',default='');a.add_argument('--db',type=Path,default=DB)
 for key in ('system','symbol','commit','kind'):a.add_argument('--'+key)
 for k in ('defects','contracts','tests','decisions','performance','tasks','symbols','systems','runes','branches','conflicts'):
  a.add_argument('--'+k,action='store_const',const=k,dest='kind')
 a.add_argument('--evidence',nargs='?',const='all');a.add_argument('--limit',type=int,default=12)
 for flag in ('json','include-stale','dependencies'):a.add_argument('--'+flag,action='store_true')
 o=vars(a.parse_args());c=connect(o.pop('db'));as_json=o.pop('json')
 results=[dict(r) for r in c.execute('SELECT * FROM conflicts LIMIT ?',(o['limit'],))] if o['kind']=='conflicts' else find(c,**o)
 if as_json:print(dump(results))
 else:
  for r in results:
   if 'title' in r:print(f"{r['id']}  {r['title']}  [{r['proof']}/{r['validity']}]  {r['path']}:{r['line'] or r['section']}\n  {dump(r['data'])[:340]}")
   else:print(dump(r))
  if not results:print('No matches. Check --include-stale or a broader evidence level.')
 c.close()
if __name__=='__main__':main()
