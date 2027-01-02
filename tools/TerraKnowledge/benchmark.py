"""Measure fresh interpreter latency, peak RSS and exact output size."""
import json,subprocess,sys,time,os,ctypes,runpy,tempfile,argparse
from pathlib import Path
def peak():
 if os.name=='nt':
  class Counters(ctypes.Structure):
   _fields_=[('size',ctypes.c_ulong),('faults',ctypes.c_ulong)]+[(s,ctypes.c_size_t) for s in 'peak working pp p np n page maxpage'.split()]
  r=Counters();r.size=ctypes.sizeof(r)
  if not ctypes.windll.psapi.GetProcessMemoryInfo(ctypes.c_void_p(-1),ctypes.byref(r),r.size):raise OSError()
  return r.peak
 import resource
 return resource.getrusage(resource.RUSAGE_SELF).ru_maxrss*(1 if sys.platform=='darwin' else 1024)
def measure(argv):
 start=time.perf_counter()
 p=subprocess.run([sys.executable,'-B',__file__,'--child',*map(str,argv)],capture_output=True,encoding='utf8',env={**os.environ,'PYTHONUTF8':'1'})
 elapsed=time.perf_counter()-start
 if p.returncode:raise RuntimeError(p.stderr[-1500:])
 return dict(seconds=round(elapsed,4),peak_rss_bytes=int(p.stderr.strip().splitlines()[-1]),stdout_bytes=len(p.stdout.encode()))
if __name__=='__main__':
 if sys.argv[1:2]==['--child']:
  sys.argv=sys.argv[2:];runpy.run_path(sys.argv[0],run_name='__main__');print(peak(),file=sys.stderr)
 else:
  from kb import HOME,DB,sha
  a=argparse.ArgumentParser();a.add_argument('--db',default=DB);a.add_argument('--root',type=Path);a.add_argument('--extra');a.add_argument('--out',default='bench.json');o=a.parse_args()
  data={}
  if o.root:
   cmd=[HOME/'build_index.py','--root',o.root,'--db',o.db]+(['--extra',o.extra] if o.extra else [])
   data['build']=measure(cmd);data['repeat']=measure(cmd)
  for n,args in [('symbol',['--symbol','ApplyFieldDelta']),('fts',['thermal conductivity']),('system',['--system','WMS','--contracts']),('commit',['--commit','877a84ad'])]:
   data[n]=measure([HOME/'query.py','--db',o.db,'--json',*args])
  with tempfile.TemporaryDirectory() as d:
   for key in 'ABCDE':
    name=Path(d)/(key+'.zip')
    args=[HOME/'build_context.py','--db',o.db,'--task','TASK-'+key,'--out',name]
    r=measure(args);b=name.read_bytes();measure(args)
    if name.read_bytes()!=b:raise RuntimeError('not reproducible')
    data[key]=dict(r,zip_bytes=len(b),sha256=sha(b))
  Path(o.out).write_text(json.dumps(data,indent=2),encoding='utf8');print(json.dumps(data))
