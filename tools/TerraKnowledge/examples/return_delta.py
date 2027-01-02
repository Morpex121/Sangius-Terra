"""Run in the unzipped agent directory after editing items.json and notes.md."""
import json,hashlib,zipfile,sys
from pathlib import Path
if len(sys.argv)!=2:sys.exit('python return_delta.py AGENT_ID')
read=lambda p:Path(p).read_text(encoding='utf8')
d=dict(schema=1,agent=sys.argv[1],baseline=json.loads(read('MANIFEST.json'))['baseline'],items=json.loads(read('items.json')))
files={p.as_posix():p.read_bytes() for pattern in ['notes.md','changes.patch','metrics.csv','tests/**/*','results/**/*'] for p in Path('.').glob(pattern) if p.is_file() and not p.is_symlink() and p.resolve().is_relative_to(Path.cwd())}
for i in d['items']:
 path=i.pop('source','notes.md')
 i['provenance']=dict(path=path,sha256=hashlib.sha256(files[path]).hexdigest(),section=i.pop('section','document'))
files['delta.json']=json.dumps(d,ensure_ascii=False,sort_keys=True).encode()
files['SHA256SUMS']=''.join(hashlib.sha256(b).hexdigest()+'  '+p+'\n' for p,b in sorted(files.items())).encode()
with zipfile.ZipFile('knowledge-delta.zip','w',zipfile.ZIP_DEFLATED) as z:
 for k,b in sorted(files.items()):z.writestr(k,b)
