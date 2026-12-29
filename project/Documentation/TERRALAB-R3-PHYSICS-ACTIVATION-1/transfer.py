from analysis import *
def transfer():
 for tag,batch in itertools.groupby(regions(),key=lambda r:r['id']):
  if not tag.startswith('G'):continue
  t=checked(tag)
  a=actors(t)[1]
  ev=[]
  for i,l in enumerate(t.splitlines(),1):
   if 'R3_CAUSE kind=' in l:ev.append((i,dict(re.findall(r'(\w+)=([^ ]+)',l.split('R3_CAUSE ')[1]))))
   m=re.search(r'IGNITION (Actor_\d+) T=',l)
   if m:ev.append((i,dict(kind='Ignition',dst=m[1])))
  for r in batch:
   if len(r['hits'])!=1:continue
   ob=r['actor']
   cm=r['dist_cm'][0]
   inside=cm<499 or r['direct'][0]
   s=r['cast_J']
   delta=s[-1]-s[0]
   ok=len(s)==2 and abs(s[0])<=.1 and (delta>.1 if inside else abs(delta)<=.1)
   K=r['T_K']
   first=next((k for k,x in enumerate(K) if abs(x-K[0])>.01),None)
   end=a[ob]['Profile'][first if first else -1][2]
   spread=[(i,x) for i,x in ev if i<end and x['kind']=='Spread' and x['dst']==ob]
   contact=[i for i,x in ev if i<end and x['kind']=='Contact' and ob in (x['src'],x['dst'])]
   paths=[]
   for i,x in spread:
    src=x['src']
    c=[j for j,y in ev if j<i and y['kind']=='Cast' and y['dst']==src]
    fire=[j for j,y in ev if j<i and y['kind']=='Ignition' and y['dst']==src]
    paths.append(dict(src=src,cast=c,ignition=fire,spread=i,frame=x['frame'],cm=x['cm']))
   yield dict(id=tag,actor=ob,cm=cm,inside=inside,cast_delta_J=delta,K=K,changed_index=first,spread_count=len(paths),sources=paths,contact_lines=contact,log=f'{tag}/game.log:{end}',path='packaged InputKey G',oracle='v6 Cast only, secondary events descriptive',status='UNKNOWN' if not inside and cm<=501 else 'PASS_SCOPED' if ok else 'FAIL')
if __name__=='__main__':table(B/'TRANSFER.csv',transfer())
