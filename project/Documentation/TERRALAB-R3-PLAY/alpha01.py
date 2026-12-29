"""One paired Gebo probe in the existing Play client. No world edits."""
from pathlib import Path
import shutil
root=Path('C:/Temp/TLR3A')
out=root/'Alpha01b'
out.mkdir()
for name in ('stamp.txt','exe.sha256'):
 shutil.copyfile(root/'C2'/name,out/name)
runs=out/'runs'
runs.mkdir()
for cast in (False,True):
 name='NGebo' if cast else 'NControl'
 seq=[]
 def add(frame,command):seq.append('DEFER '*frame+command)
 for axis,value in [('MouseX','-266.8649'),('MouseY','84.367')]:
  add(3,'Input.+key '+axis+' '+value)
  add(5,'Input.-key '+axis)
 add(8,'GetAll Actor Tags')
 add(9,'Input.+key Five')
 add(10,'Input.-key Five')
 add(15,'GetAll RuneLoadoutComponent PendingChain')
 if cast:
  add(16,'Input.+key Q')
  add(17,'Input.-key Q')
 for frame in (15,20,24,30,45,75):
  add(frame,'GetAll StaticMeshComponent RelativeLocation')
 for frame in (24,590,641):add(frame,'GetAll GravityWellActor bHidden')
 # Frame on the quit log confirms time advanced beyond the last query.
 add(645,'quit')
 text=','.join(seq)
 assert len(text)<15000
 (runs/(name+'.commands')).write_text(text,encoding='ascii')
