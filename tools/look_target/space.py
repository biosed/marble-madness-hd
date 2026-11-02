# Look target for the space art direction. Run with:
#   blender -b --factory-startup --python space.py -- OUT.png WIDTH SAMPLES
#   python3 grade.py OUT.png GRADED.png
import bpy, math, random, sys
from mathutils import Vector
random.seed(11)
a=sys.argv[sys.argv.index('--')+1:]; OUT=a[0]; W=int(a[1]); SAMPLES=int(a[2])
# Practice Race from src/native_game.c, with its per-surface colors: x0,y0,x1,y1,z,sx,sy,kind,rgb
SURF=[(0,0,8,6,14,0,0,'deck',(77,181,221)),(8,1,16,5,14,-.5,0,'ramp',(231,106,165)),(16,0,25,8,10,0,0,'deck',(236,171,73)),
(18,8,23,16,10,0,-.625,'ramp',(112,208,146)),(14,16,25,23,5,0,0,'deck',(115,183,236)),(8,18,14,22,2,.5,0,'ramp',(185,136,231)),
(0,16,8,24,2,0,0,'deck',(238,117,94)),(1,24,7,32,2,0,-.5,'ramp',(229,208,91)),(0,32,12,38,-2,0,0,'goal',(102,224,170))]
BUMP=[(20.5,3,.65,(1.0,.09,.20)),(22.5,19,.75,(1.0,.62,.05)),(4,20,.55,(.10,1.0,.55))]
MARBLE=(19.0,5.4); STEELIE=(22.6,6.2); R=.72; TARGET=(19.5,6.5,10.0)
def P(x,y,z): return (y,x,z)
def lin(c): return tuple((v/255)**2.2 for v in c)
bpy.ops.wm.read_factory_settings(use_empty=True)
S=bpy.context.scene; S.render.engine='CYCLES'; C=S.cycles; C.device='CPU'; C.samples=SAMPLES; C.use_adaptive_sampling=True; C.adaptive_threshold=.015
C.use_denoising=True; C.max_bounces=12; C.transmission_bounces=12; C.glossy_bounces=6; C.blur_glossy=.3
S.render.resolution_x=W; S.render.resolution_y=W*9//16; S.render.filepath=OUT; S.render.image_settings.file_format='PNG'
def N(m,t): return m.node_tree.nodes.new(t)
def Lk(m,a,b): m.node_tree.links.new(a,b)
def mat(name,base=(.1,.1,.1),rough=.3,metal=0.,emit=None,estr=0.,coat=0.):
    m=bpy.data.materials.new(name); m.use_nodes=True; b=m.node_tree.nodes['Principled BSDF']
    b.inputs['Base Color'].default_value=(*base,1); b.inputs['Roughness'].default_value=rough; b.inputs['Metallic'].default_value=metal
    b.inputs['Coat Weight'].default_value=coat
    if emit: b.inputs['Emission Color'].default_value=(*emit,1); b.inputs['Emission Strength'].default_value=estr
    return m
def add_mesh(name,v,f,m,smooth=False):
    me=bpy.data.meshes.new(name); me.from_pydata(v,[],f); me.update(); o=bpy.data.objects.new(name,me); S.collection.objects.link(o); me.materials.append(m)
    if smooth:
        for p in me.polygons: p.use_smooth=True
    return o
class B:
    def __init__(s): s.v=[]; s.f=[]
    def add(s,v,f):
        n=len(s.v); s.v+=v; s.f+=[[i+n for i in x] for x in f]
    def done(s,name,m,smooth=False):
        if s.v: return add_mesh(name,s.v,s.f,m,smooth)
def H(s,x,y): return s[4]+s[5]*(x-s[0])+s[6]*(y-s[1])
def tile(b,s,x0,y0,x1,y1,gap=.035,ch=.03,depth=.14):
    A=x0+gap;Cc=x1-gap;D=y0+gap;E=y1-gap
    q=[(A,D),(Cc,D),(Cc,E),(A,E)]; q2=[(A+ch,D+ch),(Cc-ch,D+ch),(Cc-ch,E-ch),(A+ch,E-ch)]
    v=[P(x,y,H(s,x,y)) for x,y in q2]+[P(x,y,H(s,x,y)-ch*.7) for x,y in q]+[P(x,y,H(s,x,y)-depth) for x,y in q]
    b.add(v,[[3,2,1,0]]+[[(i+1)%4,4+(i+1)%4,4+i,i] for i in range(4)]+[[4+(i+1)%4,8+(i+1)%4,8+i,4+i] for i in range(4)])
def box(b,x0,y0,x1,y1,z0f,z1f):
    q=[(x0,y0),(x1,y0),(x1,y1),(x0,y1)]; v=[P(x,y,z0f(x,y)) for x,y in q]+[P(x,y,z1f(x,y)) for x,y in q]
    b.add(v,[[0,1,2,3],[7,6,5,4]]+[[(i+1)%4,i,4+i,4+(i+1)%4] for i in range(4)])
hull_m=mat('hull',(.018,.020,.028),.22,1.0,coat=.5); dark=mat('under',(.006,.006,.009),.35,1.0)
hulls=B(); under=B()
for si,s in enumerate(SURF):
    x0,y0,x1,y1=s[:4]; col=lin(s[8]); k=s[7]
    # Dark gloss checker panels, a direct nod to the original's grid floors
    if k=='goal':
        ma=mat('goalA',(.82,.82,.86),.10,coat=1); mb=mat('goalB',(.006,.006,.008),.08,coat=1)
    else:
        ma=mat(f'panelA{si}',tuple(c*.05+.003 for c in col),.10,.3,col,.012,1.0); mb=mat(f'panelB{si}',tuple(c*.26+.006 for c in col),.13,.3,col,.05,1.0)
    A=B();Bb=B()
    for ix in range(int(x1-x0)):
        for iy in range(int(y1-y0)):
            tile(A if (ix+iy)%2==0 else Bb,s,x0+ix,y0+iy,x0+ix+1,y0+iy+1)
    A.done(f't{si}a',ma); Bb.done(f't{si}b',mb)
    t=lambda dz,s=s:(lambda X,Y:H(s,X,Y)+dz)
    # Tron light lines glow up from the tile gaps
    g=B(); box(g,x0,y0,x1,y1,t(-.3),t(-.05)); g.done(f'grid{si}',mat(f'gridm{si}',(0,0,0),.5,0,col,3.2))
    # Sheer walls with light bands: the original's striped cliffs, re-imagined as a hull
    box(hulls,x0,y0,x1,y1,t(-3.0),t(-.25))
    bands=B()
    for dz,th in ((-.55,.10),(-1.05,.07),(-1.55,.05),(-2.05,.035),(-2.5,.025)):
        box(bands,x0-.015,y0-.015,x1+.015,y1+.015,t(dz-th),t(dz+th))
    bands.done(f'band{si}',mat(f'bandm{si}',(0,0,0),.5,0,col,2.6))
    # Bright rails on open edges
    def open_edge(mx,my):
        for o in SURF:
            if o is s: continue
            if o[0]-.01<=mx<=o[2]+.01 and o[1]-.01<=my<=o[3]+.01: return False
        return True
    rail=B(); w=.038; st=.5
    for a0,a1,fix,axis in ((x0,x1,y0,'x'),(x0,x1,y1,'x'),(y0,y1,x0,'y'),(y0,y1,x1,'y')):
        c=a0
        while c<a1-1e-4:
            d=min(a1,c+st)
            if axis=='x':
                if open_edge((c+d)/2,fix+(-.12 if fix==y0 else .12)): box(rail,c,fix-w,d,fix+w,t(-.2),t(.11))
            else:
                if open_edge(fix+(-.12 if fix==x0 else .12),(c+d)/2): box(rail,fix-w,c,fix+w,d,t(-.2),t(.11))
            c=d
    rail.done(f'rail{si}',mat(f'railm{si}',(.02,.02,.02),.2,0,col,5.5))
    # WipEout speed pads on ramps
    if k=='ramp':
        horizontal=s[5]!=0
        dx,dy=((1 if s[5]<0 else -1,0) if horizontal else (0,1 if s[6]<0 else -1))
        length=(x1-x0) if horizontal else (y1-y0); widthv=(y1-y0) if horizontal else (x1-x0); cx0=(x0+x1)/2; cy0=(y0+y1)/2
        ch=B(); pd=0.9
        px,py=-dy,dx
        pos=-length/2+.7
        while pos<length/2-.5:
            cx,cy=cx0+dx*pos,cy0+dy*pos; hw=widthv*.27; th=.13; sw=.48
            zz=lambda X,Y:H(s,X,Y)+.012
            for sgn in(1,-1):
                q=[(cx+dx*sw,cy+dy*sw),(cx+dx*(sw+th),cy+dy*(sw+th)),(cx+px*sgn*hw+dx*th,cy+py*sgn*hw+dy*th),(cx+px*sgn*hw,cy+py*sgn*hw)]
                n=len(ch.v); ch.v+=[P(X,Y,zz(X,Y)) for X,Y in q]
                # wind each half upward regardless of direction
                a_=Vector(ch.v[n+1])-Vector(ch.v[n]); b_=Vector(ch.v[n+2])-Vector(ch.v[n])
                ch.f.append([n,n+1,n+2,n+3] if a_.cross(b_).z>0 else [n+3,n+2,n+1,n])
            pos+=pd*1.5
        ch.done(f'chev{si}',mat(f'chevm{si}',(.05,.05,.05),.2,0,(1.0,.42,.05),5.0))
    # Tapered underside: the segment floats, nothing holds it up
    mx0,my0=(x0+x1)/2,(y0+y1)/2; depth=4.5+min(x1-x0,y1-y0)*.55
    c=[(x0,y0),(x1,y0),(x1,y1),(x0,y1)]; n=len(under.v); under.v+=[P(X,Y,H(s,X,Y)-3.0) for X,Y in c]+[P(mx0+(X-mx0)*.25,my0+(Y-my0)*.25,H(s,mx0,my0)-3-depth) for X,Y in c]
    under.f+=[[n+(i+1)%4,n+i,n+4+i,n+4+(i+1)%4] for i in range(4)]+[[n+4,n+5,n+6,n+7]]
    # Engine glow at the hull's tip
    e=B(); zt=H(s,mx0,my0)-3-depth; fx=(x1-x0)*.13;fy=(y1-y0)*.13
    box(e,mx0-fx*.8,my0-fy*.8,mx0+fx*.8,my0+fy*.8,lambda X,Y,z=zt:z-.25,lambda X,Y,z=zt:z+.02); e.done(f'eng{si}',mat(f'engm{si}',(0,0,0),.5,0,col,5.0))
hulls.done('hulls',hull_m); under.done('under',dark)
def cyl(b,x,y,z0,z1,prof,n=64):
    v=[];f=[]
    for (t,r) in prof:
        z=z0+(z1-z0)*t
        for i in range(n):
            q=2*math.pi*i/n; v.append(P(x+r*math.cos(q),y+r*math.sin(q),z))
    for k in range(len(prof)-1):
        for i in range(n): f.append([k*n+(i+1)%n,k*n+i,(k+1)*n+i,(k+1)*n+(i+1)%n])
    f.append(list(range(n))); f.append([(len(prof)-1)*n+i for i in range(n-1,-1,-1)])
    b.add(v,f)
for (x,y,r,c) in BUMP:
    s=[q for q in SURF if q[0]<=x<=q[2] and q[1]<=y<=q[3]][-1]; z=H(s,x,y)
    b=B(); cyl(b,x,y,z,z+.2,[(0,r*1.18),(.5,r*1.18),(1,r*1.0)]); b.done('bb',mat('bbm',(.03,.03,.04),.2,1.0),True)
    g=B(); cyl(g,x,y,z+.17,z+.23,[(0,r*1.08),(1,r*1.08)]); g.done('bg',mat('bgm',(0,0,0),.4,0,c,7.0),True)
    d=B(); pr=[(k/16,max(.002,r*.9*math.cos(k/16*math.pi/2))) for k in range(17)]; cyl(d,x,y,z+.21,z+.21+r*.72,pr); d.done('bd',mat('bdm',tuple(q*.55 for q in c),.07,0,c,.35,1.0),True)
# Glass hero marble: the original's blue, with a light inside
mx,my=MARBLE; s=[q for q in SURF if q[0]<=mx<=q[2] and q[1]<=my<=q[3]][-1]; mz=H(s,mx,my)+R
glass=mat('glass',(.80,.90,1.0),.008); gb=glass.node_tree.nodes['Principled BSDF']; gb.inputs['Transmission Weight'].default_value=1; gb.inputs['IOR'].default_value=1.5
ab=N(glass,'ShaderNodeVolumeAbsorption'); ab.inputs['Color'].default_value=(.03,.25,.95,1); ab.inputs['Density'].default_value=2.4; Lk(glass,ab.outputs[0],glass.node_tree.nodes['Material Output'].inputs['Volume'])
bpy.ops.mesh.primitive_uv_sphere_add(segments=128,ring_count=64,radius=R,location=P(mx,my,mz)); o=bpy.context.object; o.data.materials.append(glass); bpy.ops.object.shade_smooth()
rib=mat('core',(.2,.6,1.0),.2,0,(.20,.65,1.0),3.2); rb=B(); n=96
for j in range(2):
    base=j*math.pi; v=[];f=[]
    for i in range(n+1):
        t=i/n; z=(t-.5)*R*1.3; q=base+t*3.4; w=.07*R; rr=.34*R*math.sin(t*math.pi)**.5; cx,cy=mx+rr*math.cos(q),my+rr*math.sin(q)
        v.append(P(cx-w*math.sin(q),cy+w*math.cos(q),mz+z)); v.append(P(cx+w*math.sin(q),cy-w*math.cos(q),mz+z))
    for i in range(n): f.append([2*i,2*i+1,2*i+3,2*i+2])
    rb.add(v,f)
rb.done('core',rib,True)
# Black steelie, the original's enemy
sx,sy=STEELIE; s2=[q for q in SURF if q[0]<=sx<=q[2] and q[1]<=sy<=q[3]][-1]
steel=mat('steelie',(.03,.03,.035),.07,1.0)
bpy.ops.mesh.primitive_uv_sphere_add(segments=96,ring_count=48,radius=R,location=P(sx,sy,H(s2,sx,sy)+R)); o=bpy.context.object; o.data.materials.append(steel); bpy.ops.object.shade_smooth()
# A light-cycle trail behind the marble, fading along its path
pts=[(8.4,3.0),(10,3.0),(12,3.05),(13.8,3.1),(15.4,3.2),(16.6,3.5),(17.6,4.1),(18.5,4.9),(19.0,5.4)]
def surf_z(x,y):
    c=[q for q in SURF if q[0]-.01<=x<=q[2]+.01 and q[1]-.01<=y<=q[3]+.01]; return max(H(q,x,y) for q in c)
for i in range(len(pts)-1):
    (a1,b1),(a2,b2)=pts[i],pts[i+1]; f=(i+1)/len(pts)
    t=B(); h=.42*f; t.add([P(a1,b1,surf_z(a1,b1)+.02),P(a2,b2,surf_z(a2,b2)+.02),P(a2,b2,surf_z(a2,b2)+.02+h),P(a1,b1,surf_z(a1,b1)+.02+h)],[[0,1,2,3]])
    t.done(f'trail{i}',mat(f'trailm{i}',(0,0,0),.5,0,(.10,.55,1.0),3.6*f*f))
# Space
w=bpy.data.worlds.new('space'); S.world=w; w.use_nodes=True; nt=w.node_tree; bg=nt.nodes['Background']; L_=nt.links.new
tc=nt.nodes.new('ShaderNodeTexCoord'); no=nt.nodes.new('ShaderNodeTexNoise'); no.inputs['Scale'].default_value=2.3; no.inputs['Detail'].default_value=12; no.inputs['Roughness'].default_value=.60; no.inputs['Distortion'].default_value=.8; L_(tc.outputs['Generated'],no.inputs['Vector'])
rp=nt.nodes.new('ShaderNodeValToRGB'); e=rp.color_ramp.elements; e[0].position=.42; e[0].color=(.001,.001,.004,1); e[1].position=.74; e[1].color=(.42,.05,.34,1); m1=e.new(.54); m1.color=(.012,.016,.09,1); m2=e.new(.64); m2.color=(.02,.20,.34,1); L_(no.outputs['Fac'],rp.inputs['Fac'])
vo=nt.nodes.new('ShaderNodeTexVoronoi'); vo.inputs['Scale'].default_value=240; L_(tc.outputs['Generated'],vo.inputs['Vector'])
st=nt.nodes.new('ShaderNodeMapRange'); st.inputs['From Min'].default_value=.055; st.inputs['From Max'].default_value=.0; st.inputs['To Min'].default_value=0; st.inputs['To Max'].default_value=1; L_(vo.outputs['Distance'],st.inputs['Value'])
st2=nt.nodes.new('ShaderNodeMath'); st2.operation='POWER'; st2.inputs[1].default_value=3; L_(st.outputs['Result'],st2.inputs[0])
st3=nt.nodes.new('ShaderNodeMath'); st3.operation='MULTIPLY'; st3.inputs[1].default_value=22; L_(st2.outputs[0],st3.inputs[0])
mx_=nt.nodes.new('ShaderNodeMix'); mx_.data_type='RGBA'; mx_.blend_type='ADD'; mx_.inputs['Factor'].default_value=1; L_(rp.outputs['Color'],mx_.inputs['A']); L_(st3.outputs[0],mx_.inputs['B']); L_(mx_.outputs['Result'],bg.inputs['Color']); bg.inputs['Strength'].default_value=1.0
# Camera
T=Vector(P(*TARGET)); E=T+Vector((31,31,36.5)); cd=bpy.data.cameras.new('cam'); cd.sensor_fit='VERTICAL'; cd.sensor_height=24; cd.angle_y=math.radians(18); cd.clip_end=5000; cam=bpy.data.objects.new('cam',cd); S.collection.objects.link(cam); cam.location=E; cam.rotation_mode='QUATERNION'; cam.rotation_quaternion=(T-E).to_track_quat('-Z','Y'); S.camera=cam
view=(T-E).normalized(); right=Vector((-.707,.707,0)); up=right.cross(view).normalized()
# A ringed planet far below for scale
pc=T+view*900+right*175+up*(-112); pr=115
pm=mat('planet',(.2,.1,.3),.6); pb=pm.node_tree.nodes['Principled BSDF']
tc2=N(pm,'ShaderNodeTexCoord'); nz=N(pm,'ShaderNodeTexNoise'); nz.inputs['Scale'].default_value=1.2; nz.inputs['Detail'].default_value=10; nz.inputs['Distortion'].default_value=.45
mpn=N(pm,'ShaderNodeMapping'); mpn.inputs['Scale'].default_value=(.004,.004,.095); Lk(pm,tc2.outputs['Object'],mpn.inputs['Vector']); Lk(pm,mpn.outputs['Vector'],nz.inputs['Vector'])
rr=N(pm,'ShaderNodeValToRGB'); e=rr.color_ramp.elements; e[0].position=.3; e[0].color=(.012,.008,.05,1); e[1].position=.72; e[1].color=(.42,.13,.22,1); q=e.new(.5); q.color=(.07,.03,.17,1); Lk(pm,nz.outputs['Fac'],rr.inputs['Fac']); Lk(pm,rr.outputs['Color'],pb.inputs['Base Color'])
fr=N(pm,'ShaderNodeLayerWeight'); fr.inputs['Blend'].default_value=.22; ec=N(pm,'ShaderNodeMath'); ec.operation='POWER'; ec.inputs[1].default_value=3; Lk(pm,fr.outputs['Facing'],ec.inputs[0]); em=N(pm,'ShaderNodeMath'); em.operation='MULTIPLY'; em.inputs[1].default_value=1.6; Lk(pm,ec.outputs[0],em.inputs[0]); pb.inputs['Emission Color'].default_value=(.25,.45,1.0,1); Lk(pm,em.outputs[0],pb.inputs['Emission Strength'])
bpy.ops.mesh.primitive_uv_sphere_add(segments=128,ring_count=64,radius=pr,location=pc); o=bpy.context.object; o.data.materials.append(pm); o.rotation_euler=(.5,.3,.2); bpy.ops.object.shade_smooth()
# Light: a white key for crisp gloss; surfaces supply color through their own emission
sd=bpy.data.lights.new('sun','SUN'); sd.energy=2.2; sd.color=(.92,.94,1.0); sd.angle=math.radians(1.2); so=bpy.data.objects.new('sun',sd); S.collection.objects.link(so)
left=-right; back=Vector((.707,.707,0)); to_sun=(left*.72+back*.25+Vector((0,0,.74))).normalized(); so.rotation_mode='QUATERNION'; so.rotation_quaternion=to_sun.to_track_quat('Z','Y')
S.view_settings.exposure=-.1
bpy.ops.render.render(write_still=True); print('RENDERED',OUT)
