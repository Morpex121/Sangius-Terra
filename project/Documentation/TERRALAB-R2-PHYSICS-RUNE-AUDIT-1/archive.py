from extract import *
from zipfile import ZipFile,ZIP_DEFLATED
def sha(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
dest=Path.cwd().parent/'TerraLab-R2-audit-raw-01.zip'
external=json.loads(read(A/'BUILD-PROVENANCE.json'))['external_evidence']
files={p.relative_to(R).as_posix():p for p in R.rglob('*') if p.is_file() and (p.suffix.lower() in {'.commands','.log','.csv','.png','.sav'} or p.name in ('run.json','args.txt','index.json') or p.parent==R)}
for p in external:
 f=Path(p)
 need(sha(f)==external[p],p)
 files['prior/'+f.parent.name+'/'+f.name]=f
manifest={k:sha(p) for k,p in sorted(files.items())}
with ZipFile(dest,'x',compression=ZIP_DEFLATED,compresslevel=3) as z:
 for k,p in files.items():z.write(p,k)
 z.writestr('RAW.sha256',''.join(h+'  '+k+'\n' for k,h in manifest.items()))
with ZipFile(dest) as z:
 for k,h in manifest.items():
  need(hashlib.sha256(z.read(k)).hexdigest()==h,k)
with (A/'RAW-ARCHIVE.json').open('x') as out:
 json.dump(dict(path=dest.as_posix(),sha256=sha(dest),bytes=dest.stat().st_size,files=len(files),manifest='RAW.sha256',verification='each archived file rehashed'),out,indent=2)
print(len(files),dest.stat().st_size)
