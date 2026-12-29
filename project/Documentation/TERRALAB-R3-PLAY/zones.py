from pathlib import Path
import sys
U=Path('C:/Temp/TLR3A')/sys.argv[1]/'runs'
zones={'Forest':(-220,10,8,0),'Mountain':(230,200,158,-135),'Lake':(0,-194,7,-90),'Basalt':(-170,-300,7,90),'Meadow':(300,0,7,180),'Rim':(490,0,7,180),'Ford':(102.5,42.7,27,90),'Lava':(-170,-230,7,0)}
def make(name,x,y,z,yaw):
 a=[]
 def cmd(n,s):a.append('DEFER '*n+s)
 cmd(8,'EnableCheats')
 cmd(15,f'BugItGo {x*100} {y*100} {z*100} -24 {yaw} 0')
 for f in (20,123,150):
  for s in ('CapsuleComponent RelativeLocation','CharacterMovementComponent Velocity','CharacterMovementComponent MovementMode'):
   cmd(f,'GetAll '+s)
 cmd(124,'Input.+key One')
 cmd(125,'Input.-key One')
 cmd(128,'Input.+key Q')
 cmd(129,'Input.-key Q')
 cmd(135,'Shot')
 cmd(165,'quit')
 text=','.join(a)
 assert len(text)<28500
 with (U/('NZone'+name+'.commands')).open('x') as out:out.write(text)
if __name__=='__main__':
 for k,v in zones.items():make(k,*v)
