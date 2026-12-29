from registry import *
def compare(g,k):
 for code,seq in plans.items():
  if code[0]!='B':continue
  a,b=seq[0].split()
  x,y=label(a),label(b)
  for m in mats:
   for i in range(3):
    o=dict(A=a,B=b,id_A=int(x),id_B=int(y),material=m,round=i+1,mode='debug / CastRune / frame 0')
    states={}
    for role,case in zip(('idle','A','B','AB','BA','A_then_B','B_then_A'),('Z00','S'+x,'S'+y,code,'B'+y+x,'Q'+x+y,'Q'+y+x)):
     v=g[case,m][i]
     states[role]=v
     for f in ('id','status','effect','mid_K','immediate_K','immediate_phase','immediate_cast_J','immediate_timeScale','immediate_charge','immediate_resist','immediate_gravity_s','immediate_hidden','immediate_xyz_cm'):
      o[role+'_'+f]=v[f]
    def delta(f):
     u,v=states['AB'],states[f]
     if 'UNKNOWN' in (u['status'],v['status']):return 'UNKNOWN'
     return round(u['immediate_K']-v['immediate_K'],6)
    o['AB_minus_BA_K']=delta('BA')
    o['AB_minus_seq_K']=delta('A_then_B')
    yield o
def keys(k):
 for code,runs in k.items():
  if not code.startswith('Kp'):continue
  a,b=code[2:]
  for i in range(3):
   o=dict(A=slots[int(a)],B=slots[int(b)],material='Water',round=i+1)
   for label_,c in zip(('idle','A','B','AB','BA','A_then_B','B_then_A'),('Kidle','Ku'+a,'Ku'+b,code,'Kp'+b+a,'Ks'+a+b,'Ks'+b+a)):
    s=k[c][i]
    o[label_+'_id']=s['id']
    o[label_+'_K']=s['T_K'] if s['status']!='NOT_RUN' else 'NOT_REACHED'
    o[label_+'_delta_steps_K']=[round(y-x,6) for x,y in zip(s['T_K'],s['T_K'][1:])] if s['status']!='NOT_RUN' else ''
    o[label_+'_status']=s['status']
    o[label_+'_limits']=s['limits']
   yield o
def variation():
 others=[]
 for n in (2,3):
  v={}
  for i in range(1,9):
   t=f'P{i:02}x{n}'
   text=checked(t)
   for name,out in re.findall(r'PreviewChain: Runes=\[([^\]]+)\] (.*)',text):
    need(name not in v and P[name][0]==t[:3],t)
    vec=[number(x) for x in re.findall(r'-?\d+\.\d+',out)]
    need(len(vec)==16,t)
    v[name]=vec
  need(v.keys()==P.keys(),n)
  others.append(v)
 for name,(t,out,v) in P.items():
  yield dict(chain=name,batch=t,second=others[0][name],third=others[1][name],diff2=changed(v,others[0][name]),diff3=changed(v,others[1][name]))
if __name__=='__main__':
 g,k=load()
 table(A/'ORDER.csv',compare(g,k))
 table(A/'ORDER-INPUT.csv',keys(k))
 table(A/'REPEAT-PREVIEW.csv',variation())
