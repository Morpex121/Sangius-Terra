from extract import *
def quant(v,p):
 return round(sorted(v)[math.ceil(len(v)*p)-1],5)
def metrics():
 for d in sorted(R.glob('F*/run.json')):
  if d.parent.name=='Flags':continue
  tag=d.parent.name
  t=checked(tag)
  file,=d.parent.rglob('Profile*.csv')
  h=list(csv.reader(read(file).splitlines()))
  need(h[0]==h[-2],tag)
  data=h[1:-2]
  result=dict(id=tag,frames=len(data),casts=re.findall(r'CastRune: chain \[(.+?)\] -> (\w+)',t),csv=file.relative_to(R).as_posix())
  for key in ('FrameTime','GameThreadTime','RenderThreadTime','GPUTime','Exclusive/GameThread/Physics','RHI/DrawCalls','RHI/PrimitivesDrawn'):
   v=[number(row[h[0].index(key)]) for row in data]
   if key=='FrameTime':
    need(min(v)>0 and len(v)>=60,tag)
    result['sum_ms']=round(sum(v),3)
    result['fps_avg']=round(1000*len(v)/sum(v),2)
    for p in (50,95,99):result['fps_p'+str(p)]=quant([1000/x for x in v],p/100)
   for p in (50,95,99):result[key+'_p'+str(p)]=quant(v,p/100)
  yield result
def resources():
 for path in sorted(R.glob('*/run.json')):
  v=json.loads(read(path))
  d=path.parent
  s=checked(d.name)
  mem=list(csv.DictReader(read(d/'memory.csv').splitlines()))
  def peak(k):
   return max((int(x[k]) for x in mem if x[k].isdigit()),default=0)
  yield dict(id=d.name,started=v['start'],duration_s=v['duration'],exit=v['exit'],fault=v['fault'],test=v['test'],samples=len(mem),
   working_peak_MiB=round(peak('workingBytes')/1048576,2),device_peak_MiB=peak('gpuDeviceUsedMiB'),errors=len(re.findall(': Error:',s)),
   warnings=len(re.findall(': Warning:',s)),log=d.name+'/game.log',args=d.name+'/args.txt')
if __name__=='__main__':
 table(A/'PERFORMANCE.csv',metrics())
 table(A/'RUNS.csv',resources())
