#!/usr/bin/env python3
"""Compare the decoder's packed terrain with playfield RAM from a MAME dump."""
import sys, struct
sys.path.insert(0, __file__.rsplit('/',1)[0])
import arcade_terrain as T
def main(pf_path, ram_path, level):
    img=T.Image(T.DEFAULT_IMAGE)
    lvl=T.build_level(img,level)
    pf=open(pf_path,'rb').read()
    ram=open(ram_path,'rb').read()
    # row offsets
    ro=[struct.unpack('>H',ram[0x478+2*i:0x47a+2*i])[0] for i in range(lvl.header.row_count)]
    print("row_offset_match", ro==lvl.row_offsets, "rows", len(ro))
    tbl=[struct.unpack('>H',img.b[0x1EB3A+2*k:0x1EB3C+2*k])[0] for k in range((lvl.header.row_count+1)//2)]
    bad=0;tot=0;badrows=[]
    for k,off in enumerate(tbl):
        want=T.packed_row_pair(lvl,2*k)
        got=pf[off:off+54]
        # indices from RAM, per sampler
        for n in range(44):
            r=2*k+(1 if n>=22 else 0); c=n if n<22 else n-22
            if n==43: continue
            tot+=1
            byteoff=img.b[0x1ED0A+n]; sh=img.b[0x1ED0A+0x2c+n]
            o=off+byteoff-2
            v=struct.unpack('>I',pf[o:o+4])[0]
            idx=((v>>sh)&0x7FE)>>1
            if idx!=lvl.indices[r][c]:
                bad+=1
                if len(badrows)<25: badrows.append((r,c,idx,lvl.indices[r][c]))
    print("index_cells",tot,"mismatch",bad)
    for x in badrows: print(" r=%d c=%d ram=%d decoded=%d"%x)
    # dynamic table
    dyn=[struct.unpack('>H',ram[0x76e+2*i:0x770+2*i])[0] for i in range(0x42)]
    d0=[lvl.dynamic[2*i] for i in range(0x42)]
    print("dynamic_defaults_equal", dyn==d0, [ (i,hex(a),hex(b)) for i,(a,b) in enumerate(zip(dyn,d0)) if a!=b][:20])
    print("level ram", struct.unpack('>H',ram[0x394:0x396])[0], "header ptr %08X"%struct.unpack('>I',ram[0x474:0x478])[0], "0x40065A %08X"%struct.unpack('>I',ram[0x65A:0x65E])[0])
main(sys.argv[1],sys.argv[2],int(sys.argv[3]))
