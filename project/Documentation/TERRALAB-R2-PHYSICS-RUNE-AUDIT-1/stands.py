from extract import *
def observations():
 for i in range(1,4):
  for name in ['WaterInput','WorldKeys','SupportInput','JournalInput']:
   tag=f'I{i}'+name
   t=checked(tag)
   meta=json.loads(read(R/tag/'run.json'))
   need(meta['state']=='Success',tag)
   def record(scope,data,status='PASS_RUNTIME'):
    return dict(id=tag,test=meta['test'],scope=scope,status=status,measurement=data,log=tag+'/game.log',report=tag+'/report/index.json')
   if name=='WorldKeys':
    z={}
    for l in re.findall('WF2_KEY .*',t):
     v=[float(x) for x in re.findall(r'=([-\d.]+)',l)]
     z[int(v[0])]=v[1:]
    m,v,p,e,u,dx=map(float,re.findall(r'=([-\d.]+)',re.search('WF2_PUSH .*',t)[0]))
    need(z[0][-1]==0<z[1][-1] and z[3][-1]>z[2][-1] and z[5][-3]>0 and abs(z[7][-3]-z[6][-3])<.1 and abs(z[9][-3]-z[8][-3]-1200)<.1,tag)
    need(m==50 and v>0 and dx>1 and abs(m*v-p)<1e-5 and abs(.5*m*v*v-e)<1e-6 and u<z[9][-3]*.01,tag)
    yield record('2 jumps, V, Shift x2, dynamic wall',dict(jumpVz_cm_s=[z[1][-1],z[3][-1]],vx_cm_s=[z[k][-3] for k in (5,7,9)],endXYZ_cm=z[max(z)][1:4],kg=m,vx_m_s=v,p_Ns=p,K_J=e,pawnX_m_s=u,dx_cm=dx))
   if name=='SupportInput':
    a=re.findall(r'SMS_RUN pass=(\d) flight=([\d.]+) impulse=([\d.]+) loss=([\d.]+)',t)
    need(len(a)==2 and len(re.findall(' R=196.2 guide=-147.15',t))>=2 and t.count(' R=98.1 ')>=2,tag)
    for n,f,j,e in a:
     need(all(abs(float(x)-y)<1e-8 for x,y in zip((f,j,e),(.451523641,88.58893836,196.2))),tag)
     yield record('support entry '+n,dict(reaction_N=[98.1,196.2,0],guide_Nm=-147.15,flight_s=f,impulse_Ns=j,loss_J=e))
   if name=='WaterInput':
    w=[dict(re.findall(r'(\w+)=([-\d.]+)',s)) for s in re.findall('NY_WATER step=.*',t)]
    need(len(w)==13 and all(float(x['kg'])==1 for x in w),tag)
    for j,k,h,p in [(0,293,0,1),(3,293,0,1),(4,260.17572,576809.5625,0),(9,260.17572,576809.5625,0),(10,293,1039597,1),(12,293,1039597,1)]:
     x=w[j]
     need(abs(float(x['K'])-k)<.01 and abs(float(x['E'])-h)<.1 and int(x['phase'])==p,tag)
     yield record('1kg basin step '+str(j),x)
   if name=='JournalInput':
    files={p.name:p.stat().st_size for p in (R/tag).rglob('*.sav')}
    need(len(files)==2 and min(files.values())>0 and 'Journal HISTORY loaded' in t,tag)
    yield record('F5 F6 same live actor, no mark reversal',files,'PARTIAL')
if __name__=='__main__':table(A/'STANDS.csv',observations())
