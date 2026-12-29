from pathlib import Path
import sys
U=Path('C:/Temp/TLR3A')/sys.argv[1]/'runs'
d=lambda i,s:'DEFER '*i+s
def save(n,q):
 with (U/(n+'.commands')).open('x') as out:out.write(','.join(q))
for i in [1,2,3]:
 for n,r in [('Base',10),('High',100),('Turn',10),('Hold',10)]:
  q=[]
  if r!=10:q.append(d(4,'Set ResonanceComponent CurrentChannel '+str(r)))
  q.append(d(7,'GetAll ResonanceComponent CurrentChannel'))
  for j,key in [(9,'SpaceBar'),(13,'SpaceBar'),(17,'SpaceBar'),(21,'V'),(29,'V'),(33,'LeftShift'),(37,'RightShift')]:
   if n=='Hold' and j==37:continue
   q.extend([d(j,'Input.+key '+key),d(j+(10 if n=='Hold' and j==33 else 1),'Input.-key '+key)])
  if n=='Turn':
   q.extend([d(23,'Input.+key MouseX 1028.6'),d(25,'Input.-key MouseX'),d(28,'GetAll PlayerController ControlRotation')])
  for f in [8,11,15,19,23,31,35,39,45]:
   q.extend([d(f,'GetAll CharacterMovementComponent Velocity'),d(f,'GetAll CapsuleComponent RelativeLocation')])
  save('Move'+n+str(i),q+[d(49,'quit')])
 for code in ('Ks11','Ks21','Kp11'):
  q=(U/(code+'r1.commands')).read_text().split(',')
  fixes=[d(19,'Set ResonanceComponent CurrentChannel 10'),d(20,'GetAll ResonanceComponent CurrentChannel')] if code.startswith('Ks') else [d(6,'Set ResonanceComponent CurrentChannel 100')]
  save('Diag'+code+str(i),fixes+q)
