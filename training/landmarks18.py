# Run from the source directory with the two 2 fps BGRA recordings
# normalised to 400x300 in the parent directory. Labels are frame and centre X.
from pathlib import Path
labels={
 'right':{1:[(30,155),(32,170),(33,155),(34,192)],2:[(26,65),(26,210),(26,350),(27,150),(27,265)],3:[(28,255),(29,125),(30,299)]},
 'left':{1:[(71,220),(73,211),(74,216),(75,211),(100,200),(103,240),(104,205)],2:[(68,96),(72,345)],3:[(70,171),(72,73),(99,247)],4:[(63,177),(68,196),(69,55),(80,200)]}}
def features(f,x):
 out=[]
 for row in range(8):
  for col in range(4):
   sums=[0]*3
   for y in range(16+row*24,40+row*24,4):
    for j in range(x-48+col*24,x-24+col*24,4):
     pos=4*(400*y+j)
     for c in range(3):sums[c]+=f[pos+c]
   out.extend(v//36 for v in sums)
 return out
def dist(a,b):return sum(abs(x-y) for x,y in zip(a,b))
def fit(data):
 # Class-specific medians remove small changes in camera alignment.
 models=[]
 for k,items in data.items():
  for group in items:
   models.append((k,[sorted(a)[len(a)//2] for a in zip(*group)]))
 return models
if __name__=='__main__':
 data={}
 for side,classes in labels.items():
  raw=Path('../'+side+'15.raw').read_bytes()
  for k,rows in classes.items():
   for frame,x in rows:
    f=raw[frame*480000:(frame+1)*480000]
    data.setdefault(k,[]).append([features(f,x+d) for d in (-4,-2,0,2,4)])
 for k,name,x in [(2,'nav18-window-2-1',199),(4,'nav18-window-2-0',73),(4,'nav17-window-2-4',200)]:
  f=Path('../'+name+'.raw').read_bytes()
  data[k].append([features(f,x+d) for d in (-4,-2,0,2,4)])
 models=fit(data)
 Path('landmarks18.inc').write_text(''.join('{%d,{%s}},\n'%(k,','.join(map(str,v))) for k,v in models))
