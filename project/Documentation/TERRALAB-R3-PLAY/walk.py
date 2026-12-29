# BugItGo sets MOVE_Flying. Return to ordinary movement before sampling.
from pathlib import Path
import sys
from zones import zones
root=Path('C:/Temp/TLR3A')/sys.argv[1]/'runs'
for k in zones:
 data=(root/('NZone'+k+'.commands')).read_text().split(',')
 data.insert(2,'DEFER '*17+'Walk')
 with (root/('NWalk'+k+'.commands')).open('x') as out:out.write(','.join(data))
