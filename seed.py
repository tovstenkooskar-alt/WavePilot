"""Rebuild the tiny initial ground scorer from local BGRA reference frames.
The private frames are not distributed. Normal builds use the frozen weights."""
from pathlib import Path
import math,random
labels={
'517fecde':([(78,91),(111,86),(122,102),(115,113),(138,109),(146,96),(183,131),(202,120),(261,113),(292,123),(57,104),(80,117)],[(103,86),(95,97),(110,113),(135,124),(146,120),(54,117),(90,72),(105,69),(176,95),(205,113),(96,49),(58,81)]),
'winter':([(111,94),(124,110),(145,96),(166,106),(188,94),(203,102),(230,108),(247,93),(174,72),(94,76),(121,64),(211,81)],[(127,89),(143,83),(161,72),(193,69),(230,82),(273,94),(178,113),(202,126),(219,79),(195,54),(236,58),(112,58)]),
'friend':([(111,105),(128,99),(143,96),(147,90),(154,78),(175,82),(190,76),(182,65),(164,80),(131,94),(106,96),(122,110)],[(103,90),(99,111),(122,127),(142,113),(150,71),(189,72),(205,85),(218,96),(231,80),(69,75),(89,58),(165,123)]),
'0f0d':([(141,64),(147,83),(163,98),(183,98),(197,91),(204,70),(207,50),(141,89),(174,91),(160,56),(155,74),(191,63)],[(125,62),(126,87),(155,106),(186,115),(215,54),(222,77),(180,62),(171,45),(168,54),(78,121),(295,92),(96,111)])}
def features(f,x,y):
 out=[]
 for r in (3,8,16):
  rows=[f[4*(j*320+x-r):4*(j*320+x+r+1)] for j in range(y-r,y+r+1)]
  rgb=[list(row[i:i+3]) for row in rows for i in range(0,len(row),4)]
  n=len(rgb)
  out.extend(sum(c[k] for c in rgb)/n/128-1 for k in range(3))
  avg=[sum(c)/3 for c in rgb]
  out.append(min(2,math.sqrt(max(0,sum(v*v for v in avg)/n-(sum(avg)/n)**2))/32)-.5)
  out.append(sum(max(c)-min(c) for c in rgb)/n/64-.5)
  out.append(sum(abs(avg[i]-avg[i-1]) for i in range(n) if i%(2*r+1))/n/18-.4)
 return out
rng=random.Random(741)
examples=[]
for name,sets in labels.items():
 f=Path('../'+name+'.raw').read_bytes()
 for y,pts in zip((1,0),sets):
  for a,b in pts:examples.append((features(f,a,b)+[1],y))
w=[rng.uniform(-.18,.18) for _ in range(161)]
for epoch in range(65):
 rng.shuffle(examples)
 for x,y in examples:
  hidden=[math.tanh(sum(a*b for a,b in zip(w[k*19:],x))) for k in range(8)]
  err=y-1/(1+math.exp(-sum(a*b for a,b in zip(w[152:],hidden+[1]))))
  for k,h in enumerate(hidden):
   delta=.018*err*w[152+k]*(1-h*h)
   for i,a in enumerate(x):w[19*k+i]+=delta*a
   w[152+k]+=.018*err*h
  w[-1]+=.018*err
Path('seed.hpp').write_text('#pragma once\ninline constexpr float initial[161]={\n'+',\n'.join(f'{v:.8f}f' for v in w)+'};\n')

