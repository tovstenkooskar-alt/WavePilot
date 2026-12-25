
"""Opt-in local install of a compact, validated calibration sidecar; no desktop input."""
import argparse
import json
from pathlib import Path
from math import hypot
import pilot as p
import placement as terrain
import map_calibration as mc

def image(path,viewport):
    try:
        from PIL import Image
    except ImportError as err:
        raise SystemExit('Pillow is required only to import offline screenshots.') from err
    with Image.open(path) as src:
        if src.size!=viewport:
            raise ValueError(f'{path.name}: expected exact game viewport {viewport}')
        return src.convert('RGBA').resize((p.W,p.H),Image.Resampling.BOX).tobytes('raw','BGRA')

def compile_sidecar(profile_path,manifest_fn):
    import hashlib
    if profile_path.parent.name.casefold()!='runs' or not profile_path.is_file():
        raise ValueError('choose the original recording in the WavePilot Runs folder')
    if manifest_fn.stat().st_size>64_000:
        raise ValueError('calibration manifest is too large')
    raw=profile_path.read_bytes()
    if len(raw)>p.MAX_FILE_SIZE:
        raise ValueError('oversize recording')
    profile=p.Profile(json.loads(raw.decode('utf-8')))
    fits=terrain.placements(profile)
    if not fits:
        raise ValueError('the route has no independently verifiable placement')
    first=min(fits)
    manifest=json.loads(manifest_fn.read_text(encoding='utf-8-sig'))
    label,views,holdouts=manifest['map'],manifest['views'],manifest['holdouts']
    if (not isinstance(label,str) or not 1<=len(label)<=96 or not 2<=len(views)<=5
            or not len(views)+1<=len(holdouts)<=25):
        raise ValueError('need a map name, 2–5 poses, matching holdouts and a wrong-map holdout')
    training_hash=set()
    used_paths=set()
    output={}
    def read(name):
        path=(manifest_fn.parent/name).resolve(strict=True)
        if path in used_paths:
            raise ValueError('a source image is repeated in calibration')
        used_paths.add(path)
        frame=image(path,profile.size)
        return frame,hashlib.sha256(frame).digest()
    for v in views:
        ident=v['id']
        if not isinstance(ident,str) or not 1<=len(ident)<=40 or ident in output or not 3<=len(v['images'])<=6:
            raise ValueError('each pose needs a unique ID and 3–6 distinct consecutive frames')
        ground=mc.point(v['anchor'])
        frames=[]
        for name in v['images']:
            frame,digest=read(name)
            if digest in training_hash:
                raise ValueError('training image duplicated, including under another filename')
            training_hash.add(digest)
            frames.append(frame)
        if any(terrain.blocked_preview(f) or terrain.near_wall_preview(f) for f in frames):
            raise ValueError(f'{ident}: use clear terrain without the placement silhouette')
        atlas=terrain.ground_atlas([type('View',(),{'map_view':p.map_view(f)}) for f in frames],ground)
        floor=mc.ground_window(frames,ground)
        if not atlas or not floor:
            raise ValueError(f'{ident}: too few independent recurring landmarks around the marked point')
        fit,held=atlas
        output[ident]=dict(anchor=ground,fit=fit,held=held,floor=floor)
    all_views=[mc.checked_view(v) for v in output.values()]
    verified=set(); rejected=0; observed=set(); worst=0.
    for h in holdouts:
        frame,digest=read(h['image'])
        if digest in training_hash or digest in observed:
            raise ValueError('a held-out frame duplicates training or another holdout')
        observed.add(digest)
        hit=mc.locate(all_views,frame)
        if h.get('pose') is None:
            if hit is not None:
                raise ValueError('a wrong/unseen view was recognized; calibration not activated')
            rejected+=1
        else:
            ident=h['pose']
            expected=mc.point(h['anchor'])
            own=mc.locate([mc.checked_view(output[ident])],frame)
            if not hit or not own or hypot(hit[0][0]-expected[0],hit[0][1]-expected[1])>2.5:
                raise ValueError(f'{ident}: independent held-out point not verified within 2.5 px')
            worst=max(worst,hypot(hit[0][0]-expected[0],hit[0][1]-expected[1]))
            verified.add(ident)
    if set(output)!=verified or not rejected:
        raise ValueError('need a separate successful holdout for every pose and a rejected lookalike')
    digest=mc.route_id(raw)
    result=dict(version=mc.VERSION,route=digest,viewport=list(profile.size),step=first,map=label,
                views=list(output.values()),verified=len(verified),rejected=rejected,max_holdout_error=round(worst,2))
    return mc.sidecar(profile_path,digest),result

if __name__=='__main__':
    a=argparse.ArgumentParser(description=__doc__)
    a.add_argument('--profile',required=True,type=Path)
    a.add_argument('manifest',type=Path)
    a.add_argument('--activate',action='store_true',help='write a new separate calibration only')
    args=a.parse_args()
    file,doc=compile_sidecar(args.profile,args.manifest)
    print(f"Validated {doc['verified']} independent poses; rejected {doc['rejected']} wrong/unseen views; max error {doc['max_holdout_error']} px.")
    if args.activate:
        file.parent.mkdir(parents=True,exist_ok=True)
        with file.open('x',encoding='utf-8') as writer:
            json.dump(doc,writer,separators=(',',':'),ensure_ascii=False)
        print(f'Activated separate calibration: {file.name}')
    else:
        print('Dry run. No files written; use --activate after reviewing the result.')

