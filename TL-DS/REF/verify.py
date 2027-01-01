#!/usr/bin/env python3
"""Offline inventory verification. Python 3.10+ standard library. No archive extraction."""
from pathlib import Path,PurePosixPath
import hashlib,re,sys,zipfile
p=Path(__file__).resolve().parent
def check(ok,reason):
    if not ok:sys.exit('ERROR '+str(reason))
def digest(path):
    h=hashlib.sha256()
    with path.open('rb') as f:
        for b in iter(lambda:f.read(1024*1024),b''):h.update(b)
    return h.hexdigest()
seen=set()
for line in (p/'SHA256SUMS').read_text(encoding='utf-8').splitlines():
    m=re.fullmatch(r'([a-f0-9]{64})  (.+)',line)
    check(m,line)
    h,name=m.groups();rel=PurePosixPath(name);path=p/rel
    check(not rel.is_absolute() and '..' not in rel.parts and ':' not in name and chr(92) not in name and
          path.resolve().is_relative_to(p) and name not in seen and not path.is_symlink() and path.is_file(),name)
    check(digest(path)==h,'changed '+name)
    seen.add(name)
actual={f.relative_to(p).as_posix() for f in p.rglob('*') if f.is_file() and f!=p/'SHA256SUMS'}
check(actual==seen,'unlisted or missing files '+str(actual^seen)[:320])
original=p/'ORIGINAL/TERRALAB-OPUS-HAIKU-INTEGRATION-HANDOFF-2027-01-01.zip'
check(digest(original)=='156b0b52b4fe06f00d9c4cf299816272ebd4acd375693a18e9acf75e17ec0438','original')
with zipfile.ZipFile(original) as z:check(z.testzip() is None,'original CRC')
print('OK',len(seen),'files, original SHA-256 and CRC. Integrity only. No project tests executed.')
