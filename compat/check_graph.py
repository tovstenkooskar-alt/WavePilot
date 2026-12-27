"""Directional road tests using independent synthetic and optional real frames."""
import sys
from pathlib import Path
import director as d
import routes
import endless as e

def mirrored(f):
    return b''.join(f[i:i+4] for y in range(180) for x in range(319,-1,-1) for i in [4*(320*y+x)])

def field(broken=False):
    f=bytearray(bytes([105,125,155,0])*(320*180))
    def box(x1,y1,x2,y2,bgr):
        for y in range(y1,y2):
            for x in range(x1,x2):
                k=4*(y*320+x)
                f[k:k+3]=bytes(bgr)
    for y in (57,106):
        box(40,y,280,y+10,(27,68,21))
        if broken:box(136,y,185,y+10,(105,125,155))
        for x,color in ((36,(212,123,15)),(284,(42,38,245))):
            box(x-6,y-2,x+7,y+11,(18,18,18))
            box(x-2,y-9,x+3,y-4,color)
    # Large coloured rectangles without portals are not lamps.
    box(85,77,125,94,(32,24,248))
    return f

def run():
    for f in (field(),mirrored(field())):
        score,blocked,road=d.survey(f)
        assert not blocked and len(road.paths)==len(road.final)==2,road.describe()
        units=[]
        for _ in range(2):
            q=d.strongholds(road,units)[0][1]
            assert d.in_range(q,road)
            units.append(q)
        assert abs(units[0][1]-units[1][1])>25,units
        assert all(path[0] in road.entrances and path[-1] in road.exits for path in road.paths)
    _,_,road=d.survey(field(True))
    assert not road.paths,road.describe()
    print('OK: two directed roads, mirrored gates, coverage and missing bridge')
    for name in sys.argv[1:]:
        raw=Path(name).read_bytes()
        for f in (raw,mirrored(raw)):
            score,blocked,road=d.survey(f)
            title=Path(name).stem
            if title in ('friend','outside','517fecde'):
                assert not blocked and road.paths,road.describe()
                if title in ('friend','outside'):
                    x,y=routes.pixel(road.exits[0])
                    assert y>80 and (x>168 if f is raw else x<152),road.describe()
                assert d.strongholds(road,[])
            if title=='entrances273':
                assert road.entrances and not road.exits and not road.paths and not e.locate_exit(f)
            if title=='roof':assert blocked and not road
            if f is raw:print(title,road.describe())

if __name__=='__main__':run()
