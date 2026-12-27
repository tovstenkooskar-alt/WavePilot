"""Read the green frame and the price beneath a bottom HUD card at native resolution."""
import night

# Extra small-font zero shapes, including antialiasing and video compression.
CHARS=dict(night._RESPONSIVE_DIGITS)
CHARS['0']+=(224403276243378336417523420427984150213415552767725581259915433139511362040, 448806552486756672828749231761452805467876239726649455764008044475543585784, 448806552486756672828749231761586618103684102221876662740656979969828586488, 450573502347542409714195828690130917287978304458942824054489511684447601660, 450573507397904145749363179079142557907254391674210024454012835335359038456, 450573507402840960740734742469019719266638790547794428281951907852484215288, 450573507402840960740734742469019719266638790607219177166469933819680915960, 450573527624035164846926317641066427448251378306119534782788454583386374648, 890545278588525385934136992178271942887648805722981868617716761036181784547, 901147004691793609428103766431799089271691281064335002526170190192870033400, 1805827939425430763800070838900826981922813849203951489750462202972313879032)


CHARS['5']+=(1807594874108801612626021739897540330005537925253236368472505496478054076415,)

def badges(raw,w,h):
    if len(raw)!=4*w*h:return
    rows=[]
    for y in range(h):
        line=set()
        for x in range(w):
            i=(y*w+x)*4
            b,g,r=raw[i:i+3]
            if g>98 and g-max(b,r)>60:line.add(x)
        rows.append(line)
    found=[]
    for y,line in enumerate(rows):
        line=line|{i for i in range(1,w-1) if i-1 in line and i+1 in line}
        ordered=sorted(line)
        for i,j in zip(ordered,ordered[1:]):
            if j-i<=w*.055:line.update(range(i,j))
        for l in sorted(line):
            if l-1 in line:continue
            r=l
            while r+1 in line:r+=1
            size=r-l+1
            if size<32 or size>w*.84 or any(abs((r+l)/2-u)<size*.25 for u in found):continue
            pad=max(3,round(size*.085))
            pts={(x,j) for j in range(y+round(size*.08),min(h,y+round(size*.295)))
                 for x in rows[j] if l+pad<=x<=r-pad}
            if len(pts)<size*.48:continue
            a,b,t,u=night._glyph_box(pts)
            if t==y+round(size*.08) or u>=h-1 or not .07*size<=u-t+1<=.19*size:continue
            if abs(a+b-r-l)>.11*size:continue
            if not all(any(abs(x-z)<pad for x in rows[(t+u)//2]) for z in (l,r)):continue
            found.append((r+l)/2)
            yield (r+l)/2,size,pts

def decode(pts,size):
    a,b,t,u=night._glyph_box(pts)
    width=b-a+1
    count=round(width/(size*.132))
    if not 2<=count<=7:return
    text=''
    for i in range(count):
        glyph={(x,y) for x,y in pts if i==int((x-a+.5)*count/width)}
        if not glyph:return
        shape=night._glyph_mask(glyph)
        ranks=sorted((min((shape^ref).bit_count() for ref in templates),c)
                      for c,templates in CHARS.items() if c in ('$' if i==0 else '0123456789'))
        # Five-pixel glyphs can merge a 2 into a 5. Skip ambiguous
        # small prices instead of treating a wrong amount as affordable.
        margin=15 if u-t<6 and ranks[0][0]>=45 else 10
        if ranks[0][0]>63 or (i and ranks[1][0]-ranks[0][0]<margin):return
        text+=ranks[0][1]
    if text.startswith('$') and text[1]!='0':return int(text[1:])

def read(capture,anchor):
    if not hasattr(capture,'region') or not hasattr(capture,'target'):return None
    width,height=capture.target.size
    w=min(320,round(width*.105))
    h=min(180,round(height*.123))
    cx=round(width*anchor[0]/320)
    left=max(0,min(width-w,cx-w//2))
    raw=capture.region(left,height-h,w,h)
    matches=[(abs(left+x-cx),size,pts) for x,size,pts in badges(raw,w,h)
             if abs(left+x-cx)<width*.031 and .025*width<=size<=.07*width]
    # A row of digits can resemble a second, smaller outline. Ignore it
    # only if it cannot be decoded; conflicting real amounts remain unknown.
    amounts={decode(pts,size) for _,size,pts in matches}
    amounts.discard(None)
    if len(amounts)==1:return amounts.pop()
