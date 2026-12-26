"""Read the Placed counter above the hotbar at the game's native resolution."""
import pilot as p
import night

LABEL=0x7c78f9f3f03c66060d88c03c660e0d90c03066ce0d84c13066c60d80c23c7c78f8f0c23c60000000c23060000000e1f

def number(pts,h):
    groups=p._segments(x for x,y in pts)
    if not 1<=len(groups)<=3:return
    result=''
    for group in groups:
        glyph=p.ink_box({(x,y) for x,y in pts if x in group})
        if max(y for x,y in glyph)+1<.73*h or not .22*h<=len(group)<=1.32*h:return
        mask=night._glyph_mask(glyph)
        ranks=sorted((min((mask^v).bit_count() for v in values),c)
                     for c,values in night._RESPONSIVE_DIGITS.items() if c.isdigit())
        if ranks[0][0]<30 and ranks[1][0]-ranks[0][0]>=12:
            digit=ranks[0][1]
        elif p._glyph_dist(glyph,('0110','1001','1001','1001','0110'))<=.15:
            digit='0'
        else:
            digit=p._read_glyph(glyph,'123456789')
        if digit is None:
            if ranks[0][0]>58 or ranks[1][0]-ranks[0][0]<12:return
            digit=ranks[0][1]
        result+=digit
    return int(result)

def decode(raw,width,height):
    if len(raw)!=width*height*4:return
    pts={(k%width,k//width) for k in range(width*height)
         if min(raw[4*k:4*k+3])>=170 and max(raw[4*k:4*k+3])-min(raw[4*k:4*k+3])<42}
    for rows in p._segments(y for x,y in pts):
        h=len(rows)
        if not 6<=h<=height*.58:continue
        line={(x,y) for x,y in pts if rows[0]<=y<=rows[-1]}
        # A wide word break separates Placed: from the two numbers.
        groups=p._segments((x for x,y in line),max(1,round(h*.56)))
        for left,right in zip(groups,groups[1:]):
            if not 6.1*h<left[-1]-left[0]+1<9.7*h or not 2.0*h<right[-1]-right[0]+1<8*h:continue
            if abs(left[0]+right[-1]-width)>h*2:continue
            label={(x,y) for x,y in line if left[0]<=x<=left[-1]}
            if (night._glyph_mask(label,48,8)^LABEL).bit_count()>93:continue
            digits={(x,y) for x,y in line if right[0]<=x<=right[-1]}
            # Slash may consist of several disconnected diagonal strokes.
            for start in range(right[0]+round(.48*h),right[-1]-round(1.02*h)):
                end=start+h
                slash={(x,y) for x,y in digits if start<=x<=end}
                if not slash or len(slash)>.32*h*h:continue
                if max(y for x,y in slash)-min(y for x,y in slash)<h*.7:continue
                if sum(abs(x-start+y-rows[0]-h+1)<.27*h for x,y in slash)<len(slash)*.88:continue
                a=number({q for q in digits if q[0]<start},h)
                b=number({q for q in digits if q[0]>end},h)
                if a is not None and b and 0<=a<=b:return a,b

def read(cap):
    if not hasattr(cap,'region') or not hasattr(cap,'target'):return
    width,height=cap.target.size
    left=round(width*.37)
    top=round(height*.741)
    w=width-2*left
    h=round(height*.075)
    tiles=[]
    for dx in range(0,w,320):
        tw=min(w-dx,320)
        tiles.append((tw,b''.join(cap.region(left+dx,top+dy,tw,min(h-dy,180))
                                  for dy in range(0,h,180))))
    raw=b''.join(data[y*tw*4:(y+1)*tw*4] for y in range(h) for tw,data in tiles)
    return decode(raw,w,h)
