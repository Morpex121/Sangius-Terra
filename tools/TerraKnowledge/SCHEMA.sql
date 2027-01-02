-- v2. Immutable source versions, shared compressed payloads, typed claim views.
CREATE TABLE IF NOT EXISTS meta(key TEXT PRIMARY KEY,value TEXT NOT NULL);
CREATE TABLE IF NOT EXISTS blobs(sha TEXT PRIMARY KEY,bytes INTEGER NOT NULL,body BLOB NOT NULL);
CREATE TABLE IF NOT EXISTS sources(sid INTEGER PRIMARY KEY,path TEXT NOT NULL,sha TEXT NOT NULL REFERENCES blobs,rev TEXT NOT NULL,origin TEXT NOT NULL,active INTEGER NOT NULL DEFAULT 1,seen TEXT NOT NULL,UNIQUE(path,sha,rev));
CREATE UNIQUE INDEX IF NOT EXISTS current_source ON sources(path) WHERE active=1;
CREATE INDEX IF NOT EXISTS by_hash ON sources(sha);
CREATE TABLE IF NOT EXISTS changes(seq INTEGER PRIMARY KEY,path TEXT,prior INTEGER REFERENCES sources,current INTEGER REFERENCES sources,action TEXT,stamp TEXT);
CREATE TABLE IF NOT EXISTS facts(fid INTEGER PRIMARY KEY,id TEXT NOT NULL,kind TEXT NOT NULL,title TEXT NOT NULL,data TEXT NOT NULL CHECK(json_valid(data)),sid INTEGER NOT NULL REFERENCES sources,section TEXT NOT NULL,line INTEGER,last INTEGER,proof TEXT NOT NULL,trust TEXT NOT NULL,scope TEXT NOT NULL DEFAULT 'baseline',UNIQUE(id,sid,section));
CREATE INDEX IF NOT EXISTS by_kind ON facts(kind);
CREATE INDEX IF NOT EXISTS by_sid ON facts(sid);
CREATE INDEX IF NOT EXISTS by_name ON facts(title COLLATE NOCASE);
CREATE TABLE IF NOT EXISTS tags(fid INTEGER REFERENCES facts ON DELETE CASCADE,system TEXT NOT NULL,PRIMARY KEY(fid,system)) WITHOUT ROWID;
CREATE INDEX IF NOT EXISTS by_system ON tags(system,fid);
CREATE TABLE IF NOT EXISTS edges(src TEXT,rel TEXT CHECK(rel IN ('CALLS','READS','WRITES','OWNS','DEPENDS_ON','PRODUCES','CONSUMES','VALIDATES','CONFLICTS_WITH','SUPERSEDES','IMPLEMENTS','TESTS')),dst TEXT,confidence TEXT,sid INTEGER REFERENCES sources,line INTEGER,PRIMARY KEY(src,rel,dst,sid,line)) WITHOUT ROWID;
CREATE INDEX IF NOT EXISTS inbound ON edges(dst);
CREATE INDEX IF NOT EXISTS edge_source ON edges(sid);
CREATE TABLE IF NOT EXISTS packages(digest TEXT PRIMARY KEY,agent TEXT,baseline TEXT,received TEXT);
CREATE TABLE IF NOT EXISTS conflicts(id TEXT PRIMARY KEY,subject TEXT,left_fid INTEGER REFERENCES facts,right_fid INTEGER REFERENCES facts,status TEXT DEFAULT 'open');
CREATE TABLE IF NOT EXISTS references_used(fid INTEGER REFERENCES facts ON DELETE CASCADE,path TEXT,sha TEXT,PRIMARY KEY(fid,path)) WITHOUT ROWID;
CREATE VIEW IF NOT EXISTS evidence AS
 SELECT f.*,s.path,s.rev,s.sha,s.seen,s.origin,CASE WHEN NOT s.active THEN 'superseded'
 WHEN f.scope='baseline' AND s.rev<>(SELECT value FROM meta WHERE key='baseline') THEN 'stale-revision'
 WHEN EXISTS(SELECT 1 FROM references_used r WHERE r.fid=f.fid AND NOT EXISTS(SELECT 1 FROM sources x WHERE x.path=r.path AND x.active=1 AND x.sha=r.sha)) THEN 'stale-source'
 ELSE f.trust END AS validity FROM facts f JOIN sources s USING(sid);
CREATE VIEW IF NOT EXISTS dependencies AS SELECT e.*,s.path,s.sha,s.rev FROM edges e JOIN sources s USING(sid) WHERE s.active;
CREATE VIEW IF NOT EXISTS systems AS SELECT * FROM evidence WHERE kind='systems' AND validity<>'superseded';
CREATE VIEW IF NOT EXISTS contracts AS SELECT * FROM evidence WHERE kind='contracts' AND validity<>'superseded';
CREATE VIEW IF NOT EXISTS symbols AS SELECT * FROM evidence WHERE kind='symbols' AND validity<>'superseded';
CREATE VIEW IF NOT EXISTS tests AS SELECT * FROM evidence WHERE kind='tests' AND validity<>'superseded';
CREATE VIEW IF NOT EXISTS defects AS SELECT * FROM evidence WHERE kind='defects' AND validity<>'superseded';
CREATE VIEW IF NOT EXISTS performance AS SELECT * FROM evidence WHERE kind='performance' AND validity<>'superseded';
CREATE VIEW IF NOT EXISTS decisions AS SELECT * FROM evidence WHERE kind='decisions' AND validity<>'superseded';
CREATE VIEW IF NOT EXISTS tasks AS SELECT * FROM evidence WHERE kind='tasks' AND validity<>'superseded';
CREATE VIEW IF NOT EXISTS commits AS SELECT * FROM evidence WHERE kind='commits' AND validity<>'superseded';
CREATE VIEW IF NOT EXISTS runes AS SELECT * FROM evidence WHERE kind='runes' AND validity<>'superseded';
