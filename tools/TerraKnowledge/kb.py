"""Shared database API. Never load extensions or evaluate package content."""
import csv,datetime as dt,hashlib,io,json,os,re,sqlite3,zlib,sys
from pathlib import Path
from contextlib import contextmanager
HOME=Path(__file__).resolve().parent
DB=HOME/'knowledge.sqlite'
ROOT=HOME.parents[1]
def now():return dt.datetime.now(dt.timezone.utc).isoformat(timespec='seconds')
def sha(b):return hashlib.sha256(b).hexdigest()
def dump(x):return json.dumps(x,ensure_ascii=False,sort_keys=True,separators=(',',':'),allow_nan=False)
def read(p):return Path(p).read_text(encoding='utf-8-sig')
def decode(raw):
 return raw.decode('utf-16' if raw.startswith((b'\xff\xfe',b'\xfe\xff')) else 'utf-8-sig','replace')
def get(c,k,default=None):
 r=c.execute('SELECT value FROM meta WHERE key=?',(k,)).fetchone()
 return r[0] if r else default
def setmeta(c,k,v):c.execute('INSERT OR REPLACE INTO meta VALUES(?,?)',(k,v))
def connect(path=DB,write=False):
 p=Path(path).resolve()
 c=sqlite3.connect(p if write else p.as_uri()+'?mode=ro',uri=not write,timeout=45)
 c.row_factory=sqlite3.Row
 for opt in ['foreign_keys=ON','temp_store=FILE','cache_size=-16384','busy_timeout=45000']:c.execute('PRAGMA '+opt)
 v=c.execute('PRAGMA user_version').fetchone()[0]
 if v>2 or (not write and v!=2):raise ValueError('unsupported schema; use update_index.py')
 if write and v!=2:
  try:
   c.executescript('BEGIN IMMEDIATE;\n'+read(HOME/'SCHEMA.sql'))
   if v==1:
    # v1 core schema lacked per-claim scope and provenance pins.
    if 'scope' not in [r[1] for r in c.execute('pragma table_info(facts)')]:
     c.execute("ALTER TABLE facts ADD COLUMN scope TEXT NOT NULL DEFAULT 'baseline'")
   if not get(c,'search'):
    try:c.execute("CREATE VIRTUAL TABLE search USING fts5(title,body,tokenize='unicode61 remove_diacritics 2')");setmeta(c,'search','fts5')
    except sqlite3.OperationalError:c.execute('CREATE TABLE search(title TEXT,body TEXT)');setmeta(c,'search','like')
   c.execute('PRAGMA user_version=2');c.commit()
  except BaseException:c.rollback();raise
 return c
@contextmanager
def tx(c):
 c.execute('BEGIN IMMEDIATE')
 try:yield;c.commit()
 except BaseException:c.rollback();raise
def payload(c,sid):
 row=c.execute('SELECT body FROM blobs JOIN sources USING(sha) WHERE sid=?',(sid,)).fetchone()
 return zlib.decompress(row[0])
def source(c,path,raw,rev,origin,search=True):
 h=sha(raw)
 old=c.execute('SELECT sid,sha,rev FROM sources WHERE path=? AND active=1',(path,)).fetchone()
 if old and (old[1],old[2])==(h,rev):return old[0],False
 if old:retire(c,old[0])
 c.execute('INSERT OR IGNORE INTO blobs VALUES(?,?,?)',(h,len(raw),zlib.compress(raw,3)))
 r=c.execute('SELECT sid FROM sources WHERE path=? AND sha=? AND rev=?',(path,h,rev)).fetchone()
 if r:
  sid=r[0];c.execute('UPDATE sources SET active=1 WHERE sid=?',(sid,))
 else:
  sid=c.execute('INSERT INTO sources(path,sha,rev,origin,seen) VALUES(?,?,?,?,?)',(path,h,rev,origin,now())).lastrowid
 if search:c.execute('INSERT INTO search(rowid,title,body) VALUES(?,?,?)',(sid,path,decode(raw)))
 c.execute('INSERT INTO changes(path,prior,current,action,stamp) VALUES(?,?,?,?,?)',(path,old[0] if old else None,sid,'replace' if old else 'add',now()))
 return sid,not r
def retire(c,sid):
 c.execute('UPDATE sources SET active=0 WHERE sid=?',(sid,))
 c.execute('DELETE FROM search WHERE rowid=?',(sid,))
def fact(c,sid,id,kind,title,data,systems=(),section='document',line=None,last=None,proof='static',trust='extracted',scope='baseline',refs=None):
 cur=c.execute('INSERT OR IGNORE INTO facts(id,kind,title,data,sid,section,line,last,proof,trust,scope) VALUES(?,?,?,?,?,?,?,?,?,?,?)',
 (id,kind,title,dump(data),sid,section,line,last or line,proof,trust,scope))
 if not cur.rowcount:return c.execute('SELECT fid FROM facts WHERE id=? AND sid=? AND section=?',(id,sid,section)).fetchone()[0]
 fid=cur.lastrowid
 c.executemany('INSERT OR IGNORE INTO tags VALUES(?,?)',((fid,x.upper()) for x in systems if x))
 if refs:c.executemany('INSERT INTO references_used VALUES(?,?,?)',((fid,p,h) for p,h in refs.items()))
 return fid
def edge(c,sid,a,r,b,conf='inferred',line=0):
 c.execute('INSERT OR IGNORE INTO edges VALUES(?,?,?,?,?,?)',(a,r,b,conf,sid,line))
def refs(c,paths):
 return {p:r[0] if (r:=c.execute('SELECT sha FROM sources WHERE active=1 AND path=?',(p,)).fetchone()) else 'MISSING' for p in paths if p}
def dependencies(c,systems,depth=1):
 seen=set(systems);q=list(seen)
 for _ in range(depth):
  nxt=set()
  for a in q:
   nxt.update(r[0] for r in c.execute("SELECT dst FROM dependencies WHERE src=? AND rel='DEPENDS_ON' AND confidence IN ('declared','confirmed')",(a,)))
  q=sorted(nxt-seen);seen.update(q)
 return sorted(seen)
def safe_path(s):
 if not isinstance(s,str) or not s or len(s)>400 or s.startswith('/') or any(ord(a)<32 or a in '\\:*?"<>|' for a in s):raise ValueError('unsafe path')
 for p in s.split('/'):
  if not p or p in ['.','..'] or p.endswith(('.',' ')) or p.split('.')[0].upper() in {'CON','NUL','AUX','PRN',*('COM'+str(i) for i in range(10)),*('LPT'+str(i) for i in range(10))}:raise ValueError('unsafe segment')
 return s
