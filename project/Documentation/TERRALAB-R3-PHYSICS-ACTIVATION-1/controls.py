from pathlib import Path
import sys
U=Path('C:/Temp/TLR3A')/sys.argv[1]/'runs'
def save(tag,cmds):
 s=','.join(cmds)
 assert len(s)<28500
 with (U/(tag+'.commands')).open('x') as h:h.write(s)
def load(tag):return (U/(tag+'.commands')).read_text().split(',')
def d(n,s):return 'DEFER '*n+s
for i in (1,2,3):
 for case in ('Fire','Shot','Idle','Cold'):
  q=[]
  for s in load('GOuter1'):
   if s.count('DEFER ')==27:continue
   if 'HighResShot' in s and case!='Shot':continue
   if case=='Idle' and 'key Q' in s:continue
   if case=='Cold':s=s.replace('key One','key Two')
   q.append(s)
  q.extend([d(90,'GetAll MaterialStateComponent Profile'),d(90,'GetAll RunePhysicsComponent MagicInjectionJBySource'),d(97,'quit')])
  save('N'+case+str(i),q)
 save('FOff'+str(i),['r.Rune.CastVFX 0']+load('FMix'+str(i)))
 for mode in ('On','Off'):
  q=['r.Rune.CastVFX '+str(int(mode=='On')),d(80,'csvprofile start')]
  q.extend(d(90,s) for s in load('Kp11r1') if 'Input.' in s)
  q.extend([d(230,'csvprofile stop'),d(430,'quit')])
  save('V'+mode+str(i),q)
save('NFluid',[s for s in load('Kp11r1') if 'HighResShot' not in s and 'quit' not in s]+[d(40,'shot showui'),d(49,'quit')])
