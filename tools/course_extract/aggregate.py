#!/usr/bin/env python3
import sys,collections,hashlib
sys.path.insert(0,__file__.rsplit('/',1)[0])
import arcade_terrain as T, verify_floor as V
R="/tmp/claude-1000/-home-biosed-marblemadness/bc8f9380-bbfc-4eda-83e6-4308db052ebb/scratchpad/arcade/runs/"
img=T.Image(T.DEFAULT_IMAGE)
UNMOD={0:"A B C idle D1 D2 D3 P1 P2 P3 P4 M1 M2 M3 M4 Bb1F Bb1E Bb1A Bb1C Bb1D Bb1Bb Bb1Ab".split(),1:"D1 D2 D3".split(),2:"D3".split()}
FORCED={1:["F1"],2:["F2","G2"],3:["F3","G3"],4:["F4","G4"],5:["F5","G5"]}
def agg(level,runs,label):
    lvl=T.build_level(img,level)
    tot=dict(fl=0,ok=0,s=0,so=0,l=0,lo=0,sl=0,dyn=0)
    uniq=set();cells=set();kinds=collections.Counter();bad=[]
    for run in runs:
        lvl=T.build_level(img,level)
        r=V.compare(R+run+"/log.csv",img,lvl)
        tot['fl']+=r['floor_n'];tot['ok']+=r['floor_ok'];tot['s']+=r['samp_n'];tot['so']+=r['samp_ok'];tot['l']+=r['land_n'];tot['lo']+=r['land_ok'];tot['sl']+=r['sloped'];tot['dyn']+=r['dyn_samples']
        uniq|=r['uniq'];cells|=r['cells'];kinds.update(r['kinds']);bad+=r['floor_bad'][:3]+r['samp_bad'][:3]
    lvl=T.build_level(img,level)
    reachable=[k for k,q,c in T.quad_grid(lvl) if all(q) and T.in_screen_band(*k)]
    print(f"{label} L{level}: runs {len(runs)} floor {tot['ok']}/{tot['fl']} (sloped-cell {tot['sl']}, dynamic-cell {tot['dyn']}, unique xy {len(uniq)}, cells {len(cells)} of {len(reachable)} in-band full quads) sampler16 {tot['so']}/{tot['s']} landings {tot['lo']}/{tot['l']} kinds {dict(kinds)} mismatches {len(bad)}")
    return bad
for l,rs in UNMOD.items(): 
    b=agg(l,rs,"UNMODIFIED")
    for x in b[:5]: print("  ",x)
for l,rs in FORCED.items():
    b=agg(l,rs,"FORCED-LEVEL")
    for x in b[:5]: print("  ",x)
