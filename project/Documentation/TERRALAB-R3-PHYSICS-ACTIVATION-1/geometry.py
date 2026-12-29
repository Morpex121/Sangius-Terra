from analysis import *
from cold import states
def shape(part):
 v=part['vertices']
 idx=part['indices']
 assert len(idx)%3==0
 edges=collections.Counter()
 vol=0
 for i in range(0,len(idx),3):
  a,b,c=idx[i:i+3]
  edges.update(((a,b),(b,c),(c,a)))
  x,y,z=v[a];u,w,s=v[b];m,n,r=v[c]
  vol+=x*(w*r-s*n)+y*(s*m-u*r)+z*(u*n-w*m)
 closed=all(a!=b and k==1 and edges[b,a]==1 for (a,b),k in edges.items())
 return abs(vol/6)*1e-6*part['fill_fraction'],closed,[.5*(max(d)-min(d)) for d in zip(*v)]
def inspect():
 for i in range(1,4):
  folder=U/f'Cold{i}/user/Saved/WmsCopperTests/Restore/ColdWorld/ColdZone'
  head=json.loads(read(folder/'HEAD'))
  old,new=[json.loads(read(folder/head[k]['generation_file'])) for k in ('backup','current')]
  assert old['transaction']['revision']==1 and new['transaction']['revision']==2
  assert head['current']['checksum_sha256']==new['integrity']['checksum']
  bodies=new['payload']['bodies']
  previous={b['body_id']:b for b in old['payload']['bodies']}
  loaded=states(U/f'W{i}Phase2/game.log')
  assert len(previous)==len(bodies)==len(set(b['body_id'] for b in bodies))
  live=[b for b in bodies if b['role'] in ('Side','Chip')]
  mass=sum(b['mass_kg'] for b in live)
  print(i,mass,sum(b['mass_kg'] for b in bodies),sum(b['internal_energy_j'] for b in bodies))
  print('live center cm, P kg m/s',*[tuple(sum(b['mass_kg']*getter(b)[j] for b in live)/div for j in range(3)) for getter,div in [(lambda b:b['transform']['location_cm'],mass),(lambda b:b['linear_velocity_cm_s'],100)]])
  for b in live:
   key=b['body_id']
   assert b['transform']['rotation_quat']==[0,0,0,1] and b['transform']['scale']==[1,1,1]
   part,=b['parts']
   vol,closed,ext=shape(part)
   err=abs(vol*8960-b['mass_kg'])/b['mass_kg']
   dx=math.dist(ext,list(map(float,loaded[key]['bounds'].split(','))))
   same=previous[key]['parts']==b['parts']
   yield dict(pair=i,id=key,role=b['role'],kg=b['mass_kg'],m3=vol,rel_mass_error=err,oriented_edges=closed,same_parts=same,extent_error_cm=dx,status='PASS_SCOPED' if closed and same and err<=1e-5 and dx<=.1 else 'FAIL',path='offline WMS + packaged restored root',oracle='METHOD-v5',log=f'W{i}Phase2/game.log',snapshot=(folder/head['current']['generation_file']).relative_to(U).as_posix())
if __name__=='__main__':table(B/'GEOMETRY.csv',inspect())
