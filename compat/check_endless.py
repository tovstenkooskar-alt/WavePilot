"""Use locally supplied 320x180 BGRA menu, game and annotated game samples."""
import endless as e
import autonomous as a
from check_regressions import substitute
from types import SimpleNamespace
from pathlib import Path
import tempfile,sys

def run():
    with tempfile.TemporaryDirectory() as folder,substitute(e,STATE=Path(folder)/'vote.txt'):
        for name in ('Naughty','Nice','Naughty'):
            assert e.next_vote()==name
            e.advance(name)
        assert not e.field(12,138)
        assert not e.approach((12,138),(1,0),{(x,y) for x in range(65) for y in range(130,145)})
        assert e.menu(bytes(320*180*4)) is None
        print('OK: vote order, saved choice, blank menu rejected')
        if len(sys.argv)<4:return
        vote,frame,marked=(Path(path).read_bytes() for path in sys.argv[1:4])
        assert e.menu(vote) and not e.menu(frame)
        clicks=[]
        game=SimpleNamespace(target=SimpleNamespace(size=(1920,1080)),voted=None,frame=lambda t:vote,
                             aim=lambda act:None,press=lambda act:clicks.append(act.pos),
                             report=lambda *args:None,board=lambda f:True,turn=True,units={},unverified={})
        for i in range(3):
            assert e.vote(game,vote) and e.vote(game,vote)
            assert len(clicks)==i+1
            e.advance(game.voted)
            game.voted=None
        assert clicks[0][0]>960>clicks[1][0] and clicks[0]==clicks[2]
        assert not e.locate_exit(frame) and not e.locate_exit(marked)
        if len(sys.argv)<5:return
        small=Path(sys.argv[4]).read_bytes()
        assert e.menu(small) and e.waiting(small)
        game.frame=lambda t:small
        assert e.vote(game,small)
        assert len(clicks)==4 and 580<clicks[-1][0]<820
        assert not e.scout(game,small)
        assert len(clicks)==4
        # Simulate the overlay going away, retaining exactly the same gate.
        play=bytearray(small)
        for y in range(44,139):
            k=4*(320*y+81)
            play[k:k+4*158]=bytes((72,69,82,0))*158
        assert not e.waiting(play)
        for flip in (False,True):
            img=play if not flip else b''.join(play[k:k+4] for y in range(180)
                    for x in reversed(range(320)) for k in [4*(320*y+x)])
            game.frame=lambda t:img
            game.units={}
            game.zoomed=True
            game.surveyed=False
            game.turn=False
            assert e.scout(game,img)
            game.turn=True
            assert e.verify(game,img) and not e.verify(game,frame)
            x,y=game.exit_gate
            assert all(28<=e.math.dist(q,(x,y))<=64 and e.clear_ground(q,game.layout) for q in e.sites(game))
            assert (x<26 if flip else x>294) and y<44
            for i in range(8):
                q=e.sites(game)[0]
                assert q not in game.layout
                if i<3:assert e.math.dist(q,game.exit_gate)<=64
                else:assert q in game.inner or e.math.dist(q,game.exit_gate)<=64
                assert (q[0]<96 if flip else q[0]>224)
                game.units[i]=q
            print('Exit and approach positions:',game.exit_gate,list(game.units.values()))
        game.units={}
        game.zoomed=False
        game.pos=None
        game.frame=lambda t:small
        with substitute(e.w,adjust_view=lambda *a,**kw:(_ for _ in ()).throw(AssertionError('camera during vote'))):
            assert not e.scout(game,frame)
        game.halt=None
        motions=[]
        game.frame=lambda t:play
        with substitute(e.w,adjust_view=lambda *a,**kw:motions.append(kw)):
            assert e.scout(game,play) and motions[0]==dict(dy=56) and sum(m.get("dx",0) for m in motions)==0
        if len(sys.argv)>6:
            roof=Path(sys.argv[6]).read_bytes()
            assert e.ceiling(roof) and not e.locate_exit(roof)
            assert not e.ceiling(play)
            game.zoomed=False
            motions.clear()
            game.frame=lambda t:roof if len(motions)==1 else play
            with substitute(e.w,adjust_view=lambda *a,**kw:motions.append(kw)):
                assert e.scout(game,play)
            assert motions[:2]==[dict(dy=56),dict(dy=-56)]
            print('OK: ceiling rejected and tilt undone')
        if len(sys.argv)>8:
            poor,good=(Path(path).read_bytes() for path in sys.argv[7:9])
            assert e.view_score(e.locate_exit(poor))<0
            assert e.view_score(e.locate_exit(good))>0
            for side in (-1,1):
                motions.clear()
                game.zoomed=True
                game.surveyed=False
                def angle():return sum(m['dx'] for m in motions)
                game.frame=lambda t:good if angle()==side*40 else play
                with substitute(e.w,adjust_view=lambda *a,**kw:motions.append(kw)):
                    assert e.scout(game,play)
                    assert angle()==side*40 and e.verify(game,good) and not e.verify(game,poor)
                    assert e.math.dist(game.exit_gate,(106,69))<8
            motions.clear()
            game.swept=True
            game.frame=lambda t:good if angle()>=94 else poor
            with substitute(e.w,adjust_view=lambda *a,**kw:motions.append(kw)):
                assert e.scout(game,poor) and angle()==94
            assert e.view_score(((86,20),(0,1),e.locate_exit(good)[2]))<0
            motions.clear()
            game.frame=lambda t:good if angle()==40 else play
            with substitute(e.w,adjust_view=lambda *a,**kw:motions.append(kw)):
                assert e.scout(game,play) and angle()==40
            game.units={1:(110,96)}
            with substitute(e.w,adjust_view=lambda *a,**kw:(_ for _ in ()).throw(AssertionError('moved after purchase'))):
                assert e.scout(game,good)
            game.units={}
            print('OK: close-up rejected, turn both ways, gate reacquired')
        if len(sys.argv)>9:
            original=Path(sys.argv[9]).read_bytes()
            assert e.ranked_view(original)[1]>e.ranked_view(good)[1]
            for flip in (False,True):
                img=original if not flip else b''.join(original[k:k+4] for y in range(180)
                    for x in reversed(range(320)) for k in [4*(320*y+x)])
                game.units={}
                game.frame=lambda t:img
                motions.clear()
                with substitute(e.w,adjust_view=lambda *a,**kw:motions.append(kw)):
                    assert e.scout(game,img)
                assert e.verify(game,img) and game.paired_gate
                assert e.math.dist(game.exit_gate,(286 if flip else 33,16))<4
                for i in range(3):
                    opts=e.sites(game)
                    assert opts and all(x>220 if flip else x<100 for x,y in opts)
                    game.units[i]=opts[0]
                print('Diagonal gate:',game.exit_gate,list(game.units.values()))
            game.units={}
        if len(sys.argv)>5:
            img=Path(sys.argv[5]).read_bytes()
            gate,direction,road=e.locate_exit(img)
            assert e.math.dist(gate,(111,47))<10
            fork=e.junction(gate,direction,road)
            opts=e.exit_sites(gate,direction,road,[])
            assert fork and e.math.dist(opts[0],fork)<26
            assert all(e.clear_ground(q,road) and e.math.dist(q,gate)>=27 for q in opts)
            if len(sys.argv)>9:
                motions.clear()
                game.frame=lambda t:img if angle()==80 else original
                with substitute(e.w,adjust_view=lambda *a,**kw:motions.append(kw)):
                    assert e.scout(game,original) and angle()==80
                print('OK: second turn to open fork, clearance and ramp exclusion')
            game.exit_gate,game.exit_direction,game.layout=gate,direction,road
            game.inner=e.inner_sites(gate,direction,road,img)
            game.units=dict(enumerate([(115,81),(136,74),(109,88),(144,78),(101,93),(153,74),(142,68),(100,85),(103,73)]))
            opts=e.sites(game)
            assert len(opts)>10 and all(q in game.inner for q in opts[:4])
            assert any(100<x<204 and 95<y<130 for x,y in opts[:4])
            print('Crowded gate alternatives:',opts[:4])
            for scale in (.8,.9,1,1.1,1.2):
                for reverse in (False,True):
                    sample=bytearray(len(img))
                    for y in range(180):
                        v=round((y-90)/scale+90)
                        for x in range(320):
                            u=round(((319-x if reverse else x)-160)/scale+160)
                            if 0<=u<320 and 0<=v<180:
                                k=4*(320*y+x)
                                j=4*(320*v+u)
                                sample[k:k+4]=img[j:j+4]
                    found=e.locate_exit(sample)
                    cx=160+(gate[0]-160)*scale
                    expected=(319-cx if reverse else cx,90+(gate[1]-90)*scale)
                    assert found and e.math.dist(found[0],expected)<7
            print('OK: gate at five scales in both orientations')
        if len(sys.argv)>10:
            dim=Path(sys.argv[10]).read_bytes()
            assert not e.locate_exit(dim)
            # Approximate the field behind the defeat overlay for offline tests only.
            sample=dim.translate(bytes(min(255,v*5) for v in range(256)))
            for reverse in (False,True):
                img=sample if not reverse else b''.join(sample[k:k+4] for y in range(180)
                     for x in reversed(range(320)) for k in [4*(320*y+x)])
                found,score=e.ranked_view(img)
                assert score>0 and e.math.dist(found[0],(90 if reverse else 229,16))<7
                motions.clear()
                game.frame=lambda t:img
                game.units={}
                with substitute(e.w,adjust_view=lambda *a,**kw:motions.append(kw)):
                    assert e.scout(game,img) and not motions
                game.exit_gate,game.exit_direction,game.layout=found
                game.inner=e.inner_sites(*found,img)
                game.units={}
                for i in range(4):game.units[i]=e.sites(game)[0]
                x=game.exit_gate[0]
                assert (game.units[0][0]-x)*(game.units[1][0]-x)<0
                print('Partial door, fork and approaches:',game.exit_gate,list(game.units.values()))
        game.units={}
        game.turn=False
        game.search_start=0
        game.halt=SimpleNamespace(wait=lambda t:None)
        game.frame=lambda t:frame
        with substitute(e.w,clock=lambda:3.9):
            assert not e.scout(game,frame)
        if len(sys.argv)>11:
            entrances=Path(sys.argv[11]).read_bytes()
            assert e.entrance_view(entrances)
            assert not e.locate_exit(entrances)
            mirrored=b''.join(entrances[i:i+4] for y in range(180) for x in range(319,-1,-1)
                              for i in [4*(320*y+x)])
            assert not e.locate_exit(mirrored)
            game.surveyed=False
            game.frame=lambda t:entrances
            with substitute(e.w,clock=lambda:60):
                assert not e.scout(game,entrances) and not game.surveyed
                motions.clear()
                game.turn=game.zoomed=game.swept=True
                game.frame=lambda t:good if motions else entrances
                with substitute(e.w,adjust_view=lambda *a,**kw:motions.append(kw)):
                    assert e.scout(game,entrances) and motions==[dict(dx=136)]
                    assert e.verify(game,good) and not e.verify(game,entrances)
            print('OK: no entrance-side deployment after timeout, turn and verify exit')
        print('OK: both vote scales, no camera motion over voting, entrance rejected')
if __name__=='__main__':run()
