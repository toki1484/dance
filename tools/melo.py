"""Build Melo, an original skinned pop singer with spiral pigtails and a piano skirt.

Run from the repository root with Python, NumPy and Pillow. Geometry is in
centimetres until glTF export. +X is the singer's left and +Z faces the audience.
"""
import io
import json
import math
import struct
from collections import defaultdict
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

TAU = math.tau
X, Y, Z = np.eye(3)


def smooth(a, b, x):
    t = np.clip((x-a)/(b-a), 0, 1)
    return t*t*(3-2*t)


def spline(points, steps=5):
    """Interpolating cubic through control points, including both ends."""
    knots = np.array([points[0], *points, points[-1]], dtype=float)
    a, b, c, d = [knots[i:i+len(points)-1, None] for i in range(4)]
    t = np.arange(steps)[None, :, None]/steps
    q = .5*((2*b)+(-a+c)*t+(2*a-5*b+4*c-d)*t*t+(-a+3*b-3*c+d)*t**3)
    return np.concatenate([q.reshape(-1, q.shape[2]), knots[-1:]])


# Rig. Secondary joints are separate from the human bone list.
nodes, joints, origins, groups = [], {}, [], defaultdict(list)
sides = ((-1,'right'), (1,'left'))
head, train, tail, ribbon = 'head', 'Orbit.skirt', 'Orbit.leftCurl', 'Orbit.rightCurl'
face = 'Orbit.Melo.Expressions'
hair = 'Orbit.Hair'
skin = 'ffdfd4'
gold = 'ffbd48'
cream = 'fff8f2'
rose = 'ff6189'
peach = 'ffa7b3'
berry = 'c73767'
pastel = 'b3fdf2'
mint = '32d6c8'
teal = '118d9a'
navy = '422441'
indigo = '785372'
lilac = 'bdacff'
hose = 'f8f1fc'


# Keep a five-head silhouette while making the face legible on the small display.
head_scale=np.array([1.09,1.05,1.055])
chin=np.array([0.,129.,0.])

def bone(name, parent, x, y, z=0):
    joints[name] = len(nodes)
    p = np.array([x,y,z],float)/100
    if name in (head,tail,ribbon):
        p=(chin+(100*p-chin)*head_scale)/100
    origins.append(p)
    if parent:
        k = joints[parent]
        nodes[k].setdefault('children',[]).append(joints[name])
        p = p-origins[k]
    nodes.append(dict(name=name, translation=p.tolist()))


bone('hips',None,0,80)
bone('spine','hips',0,93)
bone('chest','spine',0,107)
bone('neck','chest',0,124)
bone(head,'neck',0,132)
bone(train,'hips',0,91)
bone(tail,head,13,151,-5)
bone(ribbon,head,-13,151,-5)
for s,q in sides:
    bone(q+'UpperArm','chest',s*14,119)
    bone(q+'LowerArm',q+'UpperArm',s*36,119)
    bone(q+'Hand',q+'LowerArm',s*55,119)
    bone(q+'UpperLeg','hips',s*7,79)
    bone(q+'LowerLeg',q+'UpperLeg',s*7,44,1)
    bone(q+'Foot',q+'LowerLeg',s*7,8)
    bone(q+'Toes',q+'Foot',s*7,3,10)


def blend(axis, *steps):
    """Smooth skin weights on either side of each joint transition."""
    def weights(v):
        val = axis(v)
        prev = np.ones_like(val)
        result = {}
        name = steps[0]
        for a, b, other in steps[1:]:
            w = smooth(a,b,val)
            result[name] = prev*(1-w)
            prev = w
            name = other
        result[name] = prev
        return result
    return weights


def norm(v):
    return v/np.maximum(np.linalg.norm(v, axis=-1, keepdims=True),1e-9)


def surface(b, c, p, normals=None, uv=None):
    """Join rings. Positions are (ring, point, xyz)."""
    rows, cols, _ = p.shape
    if normals is None:
        dc = np.roll(p,-1,axis=1)-np.roll(p,1,axis=1)
        normals = np.cross(np.gradient(p,axis=0),dc)
    if b in (head,tail,ribbon):
        p=chin+(p-chin)*head_scale
        normals=normals/head_scale
    normals = norm(normals)
    a = np.arange((rows-1)*cols).reshape(rows-1,cols)
    r = np.roll(a,-1,axis=1)
    ix = np.stack([a,a+cols,r,r,a+cols,r+cols],axis=-1).flatten()
    p = p.reshape(-1,3)
    js = np.zeros((len(p),4),np.uint16)
    ws = np.zeros((len(p),4),np.float32)
    links = {b:1} if isinstance(b,str) else b(p)
    for i,(joint,weight) in enumerate(links.items()):
        js[:,i]=joints[joint]
        ws[:,i]=weight
    assert np.allclose(ws.sum(axis=1),1)
    assert np.all(np.linalg.norm(normals, axis=-1)>.99)
    if uv is not None:
        uv = uv.reshape(-1,2)
    groups[c].append((p/100,normals.reshape(-1,3),js,ws,ix,uv))


def sweep(b,c,ctrl,cols=12,steps=4,normal=Z):
    """Elliptical profile with one axis projected toward the given normal."""
    rings=spline(ctrl,steps)
    path=rings[:,:3]
    if c==hair and (b in (tail,ribbon) or np.max(path[:,2])<9):
        rings[:,3]*=1.12
        rings[:,4]*=1.065
    tangent=norm(np.gradient(path,axis=0))
    width=norm(np.cross(normal,tangent))
    depth=np.cross(tangent,width)
    a=np.arange(cols)[None,:,None]*TAU/cols
    cs=np.cos(a);sn=np.sin(a)
    p=(path[:,None,:]+sn*width[:,None,:]*np.maximum(rings[:,None,3:4],.015)+
       cs*depth[:,None,:]*np.maximum(rings[:,None,4:5],.015))
    uv=None
    if c==hair:
        u=np.broadcast_to(.5+.48*sn,(len(rings),cols,1))
        v=np.broadcast_to(np.linspace(.01,.99,len(rings))[:,None,None],u.shape)
        uv=np.concatenate((u,v),axis=-1)
    surface(b,c,p,uv=uv)


def pipe(b,c,points,w,normal=Z):
    sweep(b,c,[(*p,w,w) for p in points],8,3,normal)


def gem(b,c,x,y,z,w,h,d,twist=0,cols=12):
    u=np.linspace(.01,math.pi-.01,cols//2+1)[:,None]
    v=np.arange(cols)[None,:]*TAU/cols
    ns=np.stack(np.broadcast_arrays(np.sin(u)*np.sin(v),np.cos(u),np.sin(u)*np.cos(v)),axis=2)
    a=math.radians(twist)
    rot=np.array([[math.cos(a),-math.sin(a),0],[math.sin(a),math.cos(a),0],[0,0,1]])
    r=np.array([w,h,d])
    surface(b,c,(ns*r)@rot.T+[x,y,z],(ns/r)@rot.T)


def star(b,c,x,y,z,r,points=4):
    a=-np.arange(2*points)*math.pi/points
    rad=np.where(np.arange(2*points)%2,.4,1)*r
    u=rad*np.sin(a);v=rad*np.cos(a)
    rows=[np.stack([x+u*f,y+v*f,np.full_like(u,z+h*r)],axis=1)
          for f,h in ((.015,.39),(.75,.23),(1,.04),(.97,-.08),(.015,-.25))]
    surface(b,c,np.array(rows))


def band(b,c,rows,cols=24):
    """Horizontal rings defined by height, transverse and front-back radii."""
    a=np.arange(cols)[None,:]*TAU/cols
    y,w,d=np.array(rows).T[:,:,None]
    surface(b,c,np.stack(np.broadcast_arrays(w*np.sin(a),y,d*np.cos(a)),axis=2))


def bow(b,x,y,z,r):
    for s in (-1,1):
        # Rolled ribbon halves, with lining visible at the folded edge.
        def path(d):
            return [(x+s*u*r,y+v*r,z+w*r+d*n*r,h*r,n*r)
                    for u,v,w,h,n in [(0,0,0,.19,.16),(.45,.13,.04,.46,.27),
                                       (.94,.26,.12,.62,.22),(1.12,.29,.12,.55,.01)]]
        sweep(b,rose,path(0))
        sweep(b,berry,[(x+s*r*.26,y,z+.22*r,.04*r,.04*r),
                       (x+s*r*.58,y+.14*r,z+.32*r,.14*r,.04*r),
                       (x+s*r*.96,y+.28*r,z+.33*r,.07*r,.02*r)],8)
        gem(b,peach,x+s*.89*r,y+.55*r,z+.3*r,.09*r,.16*r,.055*r,25*s)
    gem(b,gold,x,y,z+.22*r,.36*r,.4*r,.26*r)
    gem(b,mint,x,y,z+.34*r,.24*r,.31*r,.22*r)
    star(b,cream,x-.06*r,y+.12*r,z+.56*r,.12*r)


def expression(frame):
    """Paint the continuous face atlas. Each quadrant follows the cheek mesh."""
    y, x = np.ogrid[:1024, :1024]
    blush = np.exp(-(((abs(x-512)-255)/99)**2+((y-681)/58)**2))
    shade = np.minimum(((x-512)/478)**4 + .38*((y-526)/420)**4, 1)
    nose = np.exp(-(((x-512)/23)**2+((y-706)/18)**2))
    rgb = np.empty((1024, 1024, 3))
    rgb[..., 0] = 255
    rgb[..., 1] = 231-93*blush-35*shade-62*nose
    rgb[..., 2] = 219-61*blush-25*shade-45*nose
    img = Image.fromarray(rgb.astype('uint8'))
    draw = ImageDraw.Draw(img)
    plum = '#46243d'

    def ellipse(cx, cy, rx, ry, color):
        draw.ellipse((cx-rx, cy-ry, cx+rx, cy+ry), color)

    def stroke(ctrl, w, color):
        p = spline(ctrl, 10)
        draw.line(list(map(tuple, p)), color, w, joint='curve')
        for pt in p[::len(p)-1]:
            ellipse(*pt, w/2, w/2, color)

    def polygon(ctrl, color):
        draw.polygon(list(map(tuple, spline(ctrl, 8))), color)

    def glint(cx, cy, r, color):
        draw.polygon([(cx+r*i, cy+r*j) for i, j in
                      [(1, 0),(.24,.23),(0,1.28),(-.24,.23),(-1,0),
                       (-.24,-.23),(0,-1.28),(.24,-.23)]], color)

    for s in (-1, 1):
        cx = 512 + s*187
        def eye(*pts):
            return [(cx+s*1.07*u, v) for u, v in pts]

        stroke(eye((-75,422), (14,402), (73,413)), 12, '#9b5b68')
        for k in range(-1, 2):
            u = 512+s*256+k*23
            stroke([(u-6, 694), (u+6, 675)], 6, '#ff7391')
        if frame == 2 or (s == 1 and frame == 3):
            stroke(eye((-95,597), (-15,541), (70,541), (119,574)), 23, plum)
            stroke(eye((98,564), (136,538)), 12, plum)
            continue

        polygon(eye((-109,569), (-71,491), (18,469), (100,506), (96,591),
                    (38,645), (-42,647), (-92,617)), '#fffdfd')
        # Dark limbal ring, reflected rose light and a luminous teal iris.
        iris = int(cx-10*s)
        ellipse(iris, 551, 92, 104, '#213944')
        for j in range(-97, 98):
            dx = int(82*math.sqrt(1-(j/97)**2))
            t = np.clip((j+49)/126,0,1)
            col = tuple(int(a+(b-a)*t) for a,b in zip((13,89,102),(76,255,223)))
            draw.line((iris-dx,551+j,iris+dx,551+j),col)
        ellipse(iris, 537, 37, 61, '#14384a')
        ellipse(iris, 566, 29, 28, '#087580')
        stroke([(iris-43,609), (iris-8,630), (iris+32,621)], 9, '#b1fff8')
        polygon(eye((-117,557), (-80,467), (-8,440), (84,453), (148,438), (120,478),
                    (148,478), (114,510), (125,552), (85,504), (12,471),
                    (-49,487), (-96,531)), plum)
        stroke(eye((-63,441), (-7,428), (48,429)), 5, '#ae6479')
        ellipse(iris-37, 504, 32, 31, 'white')
        ellipse(iris+35, 539, 11, 11, '#b3ebff')
        ellipse(iris-32, 578, 8, 9, '#ffbedf')
        glint(iris+42, 593, 24, '#fffde5')
    ellipse(508, 688, 8, 6, 'white')
    if frame == 0:
        stroke([(453,765),(499,790),(544,784),(574,762)], 13, '#7d394d')
        ellipse(516, 814, 14, 4, '#fffefa')
    else:
        polygon([(421,741),(511,750),(603,741),(576,823),(511,857),(448,824)], '#b1405c')
        polygon([(450,807),(512,788),(574,806),(539,842),(485,842)], '#ff91a2')
        polygon([(432,748),(509,757),(591,748),(539,770),(481,769)], '#fff5eb')
    return img.resize((512,512),Image.Resampling.LANCZOS)


def hair_ramp():
    """The crown occupies the mint half of the UVs. Coils run all the way to pink."""
    y, x = np.ogrid[0:1:512j, -1:1:256j]
    yarn = 6*np.cos(20*x+6*y) + 4*np.cos(42*x-7*y)
    lobe = np.sin((y-.258+.019*x*x+.008*np.sin(8*x))*11.94)
    shine = np.exp(-(lobe/.146)**2)
    gleam = np.exp(-((lobe-.055)/.089)**2 - ((x-.27)/.41)**2)
    sheen = ((29 + 1.1*yarn + 86*shine)*np.exp(-((x+.18)/.72)**2)
             + 71*gleam - 26*abs(x)**4)
    tone = np.empty((512,256,3))
    for i, (mint_base, mint_tip, peach_tip, rose_tip) in enumerate(zip(
            (47,163,151), (134,226,195), (255,167,163), (255,72,129))):
        tone[...,i] = (mint_base + (mint_tip-mint_base)*smooth(0,.52,y)
                       + (peach_tip-mint_tip)*smooth(.51,.685,y)
                       + (rose_tip-peach_tip)*smooth(.685,.965,y) + sheen)
    return Image.fromarray(np.clip(tone,0,255).astype('uint8'))


def fringe(path, cols=12, steps=4):
    sweep(head,hair,path,cols,steps)
    groups[hair][-1][-1][:,1] *= .47


atlas = Image.new('RGB', (1024, 1024))
for i in range(4):
    atlas.paste(expression(i), ((i%2)*512, (i//2)*512))
textures = [atlas, hair_ramp()]

# Sculpt the cranium, tapered jaw and nose. Flatten the eye plane slightly so
# catchlights remain readable at oblique angles and under changing stereo views.
y,w,front,back=spline([
    (157,.1,-1,-1.2),(156.5,4.6,4,-6),(153,10,9,-11),
    (148,12.2,11.35,-12.3),(143,12.3,11.8,-12),(139,11.7,11.9,-10.6),
    (135.5,10.2,11.4,-7.9),(132,6.9,10.2,-3),(129.6,2.4,8.8,4),
    (129,.35,7.4,6.8)],5).T[:,:,None]
a=np.arange(64)[None,:]*TAU/64
x=w*np.sin(a)
z=(front+back)/2+(front-back)/2*np.cos(a)
z+=np.maximum(np.cos(a),0)**2*(1.2*(x/6)**2*np.exp(-((y-141)/5.5)**2)
        +.9*np.exp(-((y-137.9)/1.05)**2-(x/1.45)**2))
p=np.stack(np.broadcast_arrays(x,y,z),axis=2)
uv=(p[:,:,:2]-[0,143])*[.5/26,-.5/30]+[.25,.25]
surface(head,face,p,uv=uv)

# The crown curves over the hair cap. Each lock tapers separately.
fringe([(0,159,-2,.1,.1),(0,157,-2,8,8),(0,152,-2,13,11),
                 (0,143,-4,13.7,12),(0,135,-5,11.5,9),(0,130,-4,6,4)],
      36,5)
for s,q in sides:
    for k in range(4):
        t=k/3
        fringe([
            (s*3,158.2,-1,.4,.6),(s*(10+2*t),153,-3+6*t,3.3,4),
            (s*(12+1.5*t),141,-8+12*t,2.7,4.2),
            (s*(10+4*t),133,-9+11*t,3.1,4.6),
            (s*(9+7*t),128+3*t,-9+8*t,2.2,2.5),
            (s*(13+5*t),125+3.8*t,-7+8*t,.04,.06)],12)
    fringe([(4*s,157,2,2,2),(12*s,150,4,3.2,4),
                     (12.3*s,141,6,2.5,3.3),(11.5*s,135,6,1.5,2.4),
                     (14*s,130,7,.5,.8),(16*s,131,8,.05,.05)])
    fringe([(8*s,151,8,1,2),(11*s,144,8,1.7,1.7),
                     (10.4*s,138,9,.8,1),(11*s,132,10,.04,.05)])

# Overlapping bangs split above the line of the eyes.
for path in [
    [(-4,157,2,2,2),(-11,152,5,4,4),(-12.6,146,6,2,3),(-13.4,139,7,.03,.04)],
    [(-5,157,4,2,2),(-9,153,8,4,3),(-10,147,9,3.6,3),(-11.5,141.5,9,.1,.05)],
    [(-3,157,4,1.6,2),(-5.4,153,9,4.4,3.6),(-7,149,10,2.5,2.8),(-8.12,147,11,.05,.06)],
    [(-2,158,1,1.7,2),(-4,155,8,4,3),(-4,151,11,4,2.5),(-4,149,12,1.8,1.7),(-5.7,146,12,.08,.04)],
    [(4,157,3,1,2),(11,152,3,4,4),(12.3,147,5,3,3),(14,140,6,.04,.05)],
    [(1,158,1,2.2,2),(6,155,6,4.8,3.6),(9,149,9,3.9,3.4),(11,142,8,.05,.04)],
    [(1,158,3,1.4,1.5),(4,155,8,4,3.5),(7,149,10,2.8,3),(10.5,146.8,9,.06,.05)],
    [(-3,158,2,2,2),(0,155,8,4.6,3),(.6,150,11,4,3),(3.1,148.5,12,1.84,1.6),(4.7,145.8,12,.04,.05)],
    [(2,154,10,.2,.3),(-.8,149,13,1.9,1.7),(-.96,145.2,13,.825,.91),(-2.1,142.95,12,.04,.04)]
]:
    fringe(path,14,5)

# Fine, upturned cowlick and loose curl at the parting.
fringe([(1,156,8,.35,.24),(-2.8,159,9,.74,.51),(-4,162,7,.59,.38),
        (-2,164,5,.36,.25),(2,164.2,5,.02,.02)])
fringe([(.8,157,6,.2,.2),(-1,159,6,.47,.34),(-3,162,7,.01,.02)])

# Padded headset. Curl the ear cups forward to show the stars even head-on.
for color, offset, thick in [(indigo,0,.98),(cream,.56,.92),(peach,1.35,.28)]:
    sweep(head,color,[(15.4*math.sin(t),143+(16+offset)*math.cos(t),2.2,
                       thick,2.2 if color!=peach else 1.3)
                      for t in np.linspace(-1.62,1.62,13)])
for s,q in sides:
    gem(head,indigo,s*14.2,138.8,4,3.5,5.1,4.5,0,20)
    gem(head,cream,s*15.1,138.8,5,3.7,5.4,4.3,0,24)
    gem(head,peach,s*15.7,138.8,7.2,3.1,4.38,2.9,0,20)
    gem(head,rose,s*15.9,138.8,8.7,2.71,3.7,1.73,0,20)
    star(head,cream,s*15.95,138.85,10.42,2.65,5)
    star(head,'ff9cdb',s*15.95,138.85,10.92,1.53,5)
    gem(head,rose,s*14.9,145,3,1.45,1.4,2.65)
    # Long fluttering ribbons below folded, striped bows.
    for h in (-1, 1):
        streamer = [(15,152,8,.6,.5),(18+h,148,7,1.42,.4),
                    (22+h,145+h,5,1.64,.35),(22+4*h,141+2*h,3,1.42,.07)]
        fold = [(16,152,8,1.3,.48),(16+3*h,152-h,8,2.2,.68),
                (16+4.8*h,153-3*h,8,2.16,.54),(16+5*h,153.4-3*h,8,2,.11)]
        for path in (streamer,fold):
            sweep(head,rose,[(s*x,y,z,w,d) for x,y,z,w,d in path])
            sweep(head,cream,[(s*x,y,z+d,w*.42,.16) for x,y,z,w,d in path])
    star(head,berry,16*s,152,9,4.6,5)
    star(head,peach,16*s,152,9.4,4.36,5)
    star(head,cream,16*s,152,9.99,3.94,5)
    star(head,'6cdcfb',16*s,152,10.39,3.39,5)
    star(head,cream,15.5*s,152.84,11.57,.91)


def twintail(s, joint):
    # One continuous path through the curls. Between each pair of crests the
    # ribbon turns away from the audience, exposing a large central opening.
    path = np.array([
        (11,150,-5,2,2),(16,154,-5,4.5,4),(22,155,-6,5.8,4.4),
        (28,147,-10,6.5,4),(27,138,-16,5.5,3.4),(21,133,-13,5.3,3.2),
        (24,138,-7,5.8,3.3),(33,141,-6,6.2,3.7),(42,138,-10,5.7,3.6),
        (46,127,-17,4.8,3.2),(41,117,-23,4.6,3),(31,116,-22,4.5,3),
        (26,121,-16,4.5,3),(31,127,-10,4.8,3.2),(41,125,-12,4.8,3),
        (46,114,-18,4.5,2.8),(45,105,-21,4.2,2.6),(41,103,-20,3.9,2.4),
        (34,108,-14,3.5,2.4),(38,113,-11,3.1,2.3),(45,109,-12,3,2),
        (46,100,-17,3.3,2.3),(41,92,-20,3.6,2),(31,91,-18,2.9,1.8),
        (27,99,-13,1.6,1.4),(29,106,-13,.62,.5),(33,106,-14,.04,.04)])
    t = np.linspace(0,1,len(path))
    for shift, scale, steps, cols in [(0,1,5,16),(-1,.48,5,12),(.76,.37,4,12),
                                       (-1.46,.07,4,7),(1.2,.088,4,7)]:
        p = path.copy()
        fan = shift*smooth(0,.1,t)
        p[:,0] += fan*(2.1+3.25*np.cos(t*TAU*2.3)) + 1.15*s*np.sin(t*TAU)
        p[:,1] += fan*(2.6+1.7*np.sin(t*TAU*1.7)) + 2.42*s*t - 6.5*smooth(.51,.88,t)
        p[:,2] += fan*(3.5*np.sin(t*TAU*2.3)+1)
        p[:,3:] *= (1 - .18*smooth(.26,.92,t))[:,None]
        if shift:
            p=p[:int(len(p)-2.75*abs(shift))]
            p[-3:,3:] *= np.array([[.9],[.5],[.022]])
        p[:,0] *= s
        p[:,3:] *= scale
        sweep(joint,hair,list(p),cols,steps)
        _,_,indices,weights,_,uv = groups[hair][-1]
        uv[:,1] *= (len(p)-1)/(len(path)-1)
        # The bow carries the roots. Tips follow part of the upper body motion
        # so a nod cannot throw the entire helix through the dancer's arms.
        amount = .71*smooth(.12,.67,uv[:,1])
        indices[:,1] = joints['chest']
        weights[:,0] = 1-amount
        weights[:,1] = amount


twintail(1,tail)
twintail(-1,ribbon)
for s,joint in ((1,tail),(-1,ribbon)):
    for path in [
        [(13,151,4,.2,.2),(18,157,-1,1.1,.72),(25,158,-3,2,.93),
         (31,151,-4,2.5,1.36),(30,144,-5,1.64,1.17),(26,141,-7,.64,.5),
         (24,142,-10,.02,.02)],
        [(13,150,3,.2,.2),(17,156,.2,1.32,.76),(25,156,1,1.8,1.35),
         (28,151,-1,2,1.47),(25,143,-3,1.48,1.15),(22,138,-1,.35,.26),
         (25,137,0,.02,.02)],
        [(15,153,0,.06,.06),(21,160,-1,.3,.23),(26,160,-3,.37,.32),
         (32,155,-4,.42,.35),(33,148,-4,.32,.21),(29,142,-3,.02,.02)],
        [(16,151,5,.07,.07),(22,154,4,.6,.64),(27,149,3,.76,.73),
         (24,142,2,.51,.42),(24,137,4,.32,.21),(28,137,4,.02,.02)]
    ]:
        sweep(joint,hair,[(x*s,y,z,w,d) for x,y,z,w,d in path],10,5)
        groups[hair][-1][-1][:,1] *= .42


# Blended upper-body influences keep the jacket, collar and belt together.
top=blend(lambda p:p[:,1], 'hips',(84,95,'spine'),(97,110,'chest'))
neck=blend(lambda p:p[:,1], 'chest',(120,125,'neck'),(126,134,head))
sweep(neck,skin,[(0,136,0,4,4),(0,130,0,3.6,3.8),
                 (0,124,0,4.3,4.8),(0,120,0,7,5)])

# Mint roll-neck and cropped varsity jacket.
sweep(top,mint,[(0,124,0,4.4,4.2),(0,122,0,11,6),
                (0,118,0,14,8),(0,111,.7,13.6,9.2),(0,102,0,11.4,8),
                (0,94,0,10.8,8),(0,88,0,12.3,9)],32,5)
band(neck,teal,[(127,4.7,4.9),(124,5.2,5.4),(123,7.7,5.9)])
star(top,berry,0,121.5,7.2,2,5)
star(top,gold,0,121.5,7.6,1.6,5)


def panel(b,c,p):
    """Join the front and back of an open fabric panel at its edges."""
    surface(b,c,np.concatenate((p,p[:,::-1]*[.995,1,.995]),axis=1))


for s,q in sides:
    # Rings cover the back from the opening on each side. Lapels follow the slit.
    y,w,d,gap=spline([(124,5,5,.24),(122,12.7,7,.32),(118,15.6,9.4,.4),
                      (111,15.2,11.2,.47),(105,14.7,10,.43),(101,13.2,8.6,.42),
                      (100,14.2,9.3,.47),(96,13.3,9,.48)],3).T[:,:,None]
    def jacket(c,start,end,offset=0,rows=slice(None),n=10):
        u=np.linspace(start,end,n)[None,:]
        a=gap+(math.pi-gap)*u
        p=np.stack(np.broadcast_arrays(s*(w+offset)*np.sin(a),y,
                                       (d+offset)*np.cos(a)),axis=2)
        panel(top,c,p[rows,::s])
    jacket(cream,0,.36)
    jacket(rose,.36,1,n=18)
    jacket(peach,0,.012,.16,n=2)
    jacket(rose,.08,1,.28,slice(15,None),24)
    for j in [16,18]:
        jacket(cream,.08,1,.55,slice(j,j+2),24)
    for j in [4,8,12,16,20]:
        a=gap[j,0]+.1
        x=s*w[j,0]*math.sin(a)
        z=d[j,0]*math.cos(a)
        gem(top,indigo,x,y[j,0],z+.08,.68,.7,.35)
        gem(top,cream,x,y[j,0]+.1,z+.25,.5,.54,.31)
    pipe(top,rose,[(s*9,103,8),(s*11,105,6.8),(s*13,107,5.1)],.67)
    gem(top,gold,s*9,103,8.6,.44,.58,.25)
for c,z,r in [(berry,8.2,3.8),(gold,8.6,3.46),(cream,9,2.48)]:
    star(top,c,-10.2,115.7,z,r,5)

# White belt, pink belt loops and a rectangular buckle.
band(top,berry,[(94,11.3,8.5),(89,14.65,10.4)])
band(top,cream,[(93.4,11.96,9.05),(89.6,14.5,10.42)])
for s,q in sides:
    pipe(top,rose,[(s*6,94,7.7),(s*7,91.4,8.5),(s*7.6,89,9.1)],.95)
    gem(top,berry,s*4.5,91.5,9.45,.35,.35,.26)
    pipe(top,indigo,[(2.85*s,93.6,9),(2.85*s,89.6,10.6)],.43)
    pipe(top,indigo,[(-2.9,91.6+s*2,9.8-s*.8),(2.9,91.6+s*2,9.8-s*.8)],.43)
pipe(top,gold,[(0,91.5,10.1),(3,91.5,10.1)],.34)


# Bell skirt with a keyboard inset. Each octave has seven white keys with the
# accidentals set back from the hem in groups of two and three.
dress=blend(lambda p:-p[:,1],'hips',(-90,-84,train))


def pleat(a):
    # Folded edge with a tight crease and a broad outward roll.
    return np.cos(a)+.38*np.sin(2*a)


def flounce(bands,folds,depth=.85):
    a=np.arange(240)[None,:]*TAU/240
    for (y0,r0,f0,s0,_),(y1,r1,f1,s1,c) in zip(bands,bands[1:]):
        u=np.linspace(0,1,3)[:,None]
        wave=pleat(a*folds)
        radius=r0+(r1-r0)*u+(f0+(f1-f0)*u)*wave
        height=y0+(y1-y0)*u+(s0+(s1-s0)*u)*wave
        surface(dress,c,np.stack([radius*np.sin(a),height,depth*radius*np.cos(a)],axis=2))


flounce([(86,13,0,0,None),(70,23,.8,.2,teal),(63,27.7,1.1,.65,mint),
         (59,31.7,1.45,1.2,mint),(58.4,32.1,1.45,1.2,gold),(58.1,31.8,1.45,1.2,gold)],24)


def piano_key(c,i,width,end,offset):
    u=np.linspace(-width,width,5)[None,:]
    a=(i+u)*TAU/42
    t=np.linspace(0,end,5)[:,None]
    r=22+9*t+.8*t*pleat(14*a)+offset
    y=78-15*t+.52*t*pleat(14*a)
    panel(dress,c,np.stack([r*np.sin(a),y,.85*r*np.cos(a)],axis=2))


for i in range(42):
    piano_key(navy,i,.505,1,0)
    piano_key(cream,i,.458,1,.19)
    if i%7 in (0,1,3,4,5):
        piano_key('291d38',i+.5,.28,.78,.53)

flounce([(90,14.1,0,0,None),(85,18.6,.6,.3,rose),(81,22.2,.8,.4,rose),
         (74,27.7,1.1,.71,rose),(73.2,28.2,1.1,.72,cream),
         (72.3,28.8,1.18,.74,rose),(71.85,29.1,1.2,.78,cream),
         (71.25,29.5,1.38,.8,rose),(70.8,29.4,1.36,.81,berry)],12)


def chain(t):
    a=t*.94
    u=math.cos(t*1.57)
    radius=16+6.45*u+.7*pleat(a*12)
    return (radius*math.sin(a),89-6.9*u,.85*radius*math.cos(a))


pipe(dress,'c08338',[chain(t) for t in np.linspace(-1,1,21)],.28)
for t in np.linspace(-1,1,11):
    x,y,z=chain(t)
    star(dress,gold,x,y,z+.35,1.42,5)
# Grosgrain tails and matching loop highlights on the hip bow.
for s in (-1,1):
    sweep(dress,cream,[(13+s*1.2,87.2,15.5,.4,.25),(13+s*3,88,16,1.95,.46),
                       (13+s*5,88.65,16,2.8,.53),(13+s*6.3,88.9,15.8,2.9,.16)])
    path=[(14,86,14,.9,.35),(17+s*1.8,82,16,2.2,.63),
          (21+s*2.5,76,19,2.7,.52),(24+s*4,69+s*2,20,2,.26)]
    sweep(dress,rose,path)
    sweep(dress,cream,[(x,y,z+d,w*.64,.23) for x,y,z,w,d in path])
bow(dress,13,87,14,6.25)
star(dress,gold,13,87,17.45,3.65,5)
star(dress,cream,13,87,18.05,2.33,5)

for s,q in sides:
    upper,lower,hand = [q+name for name in ('UpperArm','LowerArm','Hand')]
    arm=blend(lambda p:abs(p[:,0]),'chest',(9,18,upper),(31,41,lower),(53,57,hand))
    def sleeve(c,ctrl,cols=14):
        sweep(arm,c,[(s*x,119,z,r,d) for x,z,r,d in ctrl],cols)
    sleeve(skin,[(11,0,4.2,4.8),(17,0,4,4.5),(27,0,3.3,3.5),(34,0,2.9,2.9),
                 (36,-.3,2.85,2.95),(41,0,3,2.7),(49,0,2.6,2.2),(55,0,2.1,1.8)])
    # Color-blocked sleeves share a silhouette, even when the elbows bend.
    # The open panels roll into each other at the underarm seam.
    def sleeve_panel(c,ctrl,lo,hi):
        u,cy,r=spline(ctrl,3).T[:,:,None]
        a=np.linspace(lo,hi,14)[None,:]
        def fabric(delta):
            return np.stack(np.broadcast_arrays(s*u,119+cy+(r+delta)*np.cos(a),
                                                 (r+delta)*np.sin(a)),axis=2)
        surface(arm,c,np.concatenate((fabric(0)[:,::-s],fabric(-.14)[:,::s]),axis=1))
    profile=[(10,0,3),(15,0,6.7),(19,0,7.15),(23,0,6.85),(28,0,6.7),
             (34,0,6.7),(36,0,6),(39,-.3,6.75),(44,-.6,7.1),
             (47,-.7,7.3),(48,-.5,6.6),(49,-.3,6.65),(50.5,0,4)]
    sleeve_panel(cream,profile,1.47,TAU-1.47)
    sleeve_panel(rose,profile,-1.47,1.47)
    for k in (22,25):
        sleeve_panel(cream,[(k,0,7.14),(k+1.45,0,7.05)],-1.47,1.47)
    sleeve(rose,[(50,0,4.2,4.2),(51,0,4.6,4.6),(55,0,4.3,4.3),(55.3,0,2,2)])
    for k in (51,53):
        sleeve(cream,[(k,0,4.75,4.75),(k+1,0,4.66,4.66)])
    # Open right hand, left hand pointing.
    sleeve(skin,[(53,0,2,1.6),(56,0,2.7,1.8),(60,.2,3.4,1.7),
                 (62,.3,3,1.45),(62.6,.3,1.1,1)])
    for k,(length,angle) in enumerate([(6.4,1.4),(6.6,.34),(5.7,-.77),(4.4,-1.6)]):
        y=121.35-1.57*k
        if s==1 and k:
            sweep(hand,skin,[(61,y,.3,.97,1.1),(64-k*.3,y,.65,.89,.9),
                             (64.4-k*.3,y,2.3,.87,.8),(62.6,y,3,.8,.81),
                             (61,y,2.2,.37,.47)],10,3,Y)
        else:
            sweep(hand,skin,[(s*61,y,.3,.93,1.1),(s*(62+.4*length),y+.39*angle,.65,.8,.86),
                             (s*(62+.91*length),y+angle,1+.35*k,.64,.69),
                             (s*(62+length),y+angle,1.1+.35*k,.07,.06)],8,3)
    dy=4 if s==1 else 0
    sweep(hand,skin,[(s*56,120,.9,1.2,.7),(s*58,121.4,1.3,1.5,1.1),
                     (s*60,123-dy*.5,2,1,1),(s*62,124.5-dy,2.7,.78,.79),
                     (s*62.5,124.8-dy,2.7,.07,.07)],10)

    thigh,shin,foot=[q+name for name in ('UpperLeg','LowerLeg','Foot')]
    leg=blend(lambda p:-p[:,1],thigh,(-50,-39,shin),(-12,-6,foot))
    x=s*7
    def stocking(c,ctrl,cols=18):
        sweep(leg,c,[(x,y,z,w,d) for y,z,w,d in ctrl],cols)
    stocking(hose,[(82,0,6.8,7.3),(72,0,7.9,7.8),(61,.6,6.7,6.65),(51,1,5.15,5.1),
                   (44,1,4.48,4.7),(41,.45,4.3,4.5),(33,-.6,4.75,5.1),
                   (24,-.65,4.1,4.3),(15,-.1,3.2,3.2),(9,0,2.95,3)])
    stocking(cream,[(18,-.2,4.8,4.9),(12,.3,4.7,5),(8,1.5,4.5,5.5),(6,2,4.3,6)])
    stocking(mint,[(19,-.3,3.4,3.4),(19.3,-.3,5,5),(17.5,-.2,5.4,5.5)])
    stocking(rose,[(17.7,-.2,5.45,5.55),(15.3,-.2,5.45,5.55)])
    stocking(mint,[(15.3,-.2,5.45,5.55),(14,-.2,5,5.4)])
    # Shaped heels, soles and rounded toecaps.
    def shoe(c,profile):
        angle=np.arange(32)[None,:]*TAU/32
        y,w,front,back=np.array(profile).T[:,:,None]
        z=(front+back)/2+(front-back)/2*np.cos(angle)
        # Broad toe box and tucked heel.
        xx=x+w*np.sin(angle)*(1+.14*np.cos(angle))
        surface(foot,c,np.stack(np.broadcast_arrays(xx,y,z),axis=-1))
    shoe(cream,[(13,4.44,4.7,-4.5),(10,4.72,7,-5),(8,4.94,10,-5.2),
               (7.1,5.05,13.8,-5.25),(5.5,5.23,16,-5.5),(3,5.5,16.5,-5.6)])
    shoe(peach,[(3.3,5.55,16.55,-5.65),(2.3,5.57,16.6,-5.68)])
    shoe(rose,[(2.3,5.57,16.6,-5.68),(1.9,5.7,16.8,-5.8),(.3,5.7,16.8,-5.8),
               (.1,5.4,16.6,-5.5),(.1,.02,5.6,5.5)])
    # Tie the lower laces to the foot so ankle flexion can't hide them.
    for v,z0,z1 in [(7.6,13,9.6),(9.8,9.6,7.8),(12,7.8,6.7)]:
        for d in (-1,1):
            pipe(foot,rose,[(x-2.25*d,v,z0-.8),(x,v+1.1,(z0+z1)*.5+.1),
                            (x+2.25*d,v+2.2,z1-.8)],.46,Y)
            gem(foot,gold,x-2.25*d,v,z0-.8,.61,.61,.61)
    for d in (-1,1):
        pipe(foot,peach,[(x+2.5*d,7.3,12.3),(x+2.7*d,9.7,8.5),
                         (x+2.7*d,12,6.9),(x+2.55*d,14,5.7)],.62,Y)
    pipe(foot,peach,[(x-4.1,4.1,12),(x-2.75,6.3,13),(x,7.45,13.6),
                     (x+2.75,6.3,13),(x+4.1,4.1,12)],.34,Y)
    bow(leg,x,15.7,5.6,3.2)
    # Tilted star patch follows the outer side of each high-top.
    for color,depth,size in [(berry,0,2.85),(gold,.3,2.62),(cream,.58,1.85)]:
        a=-np.arange(10)*math.pi/5
        r=np.where(np.arange(10)%2,.48,1)*size
        u=(r*np.sin(a))[:,None]*[.6,0,-s*.8]+(r*np.cos(a))[:,None]*Y
        p=np.array([[x+s*4.1,11.55,3.3]+u*f+(depth+h)*np.array([s*.8,0,.6])
                    for f,h in [(.01,.61),(.8,.32),(1,0),(.95,-.58),(.01,-.82)]])
        surface(leg,color,p)

# glTF 2.0 binary writer. Materials share the two embedded texture resources.
data=bytearray()
views, accessors, primitives, materials, images=[],[],[],[],[]


def block(payload):
    views.append(dict(buffer=0,byteOffset=len(data),byteLength=len(payload)))
    data.extend(payload)
    data.extend(bytes(-len(data)%4))
    return len(views)-1


def accessor(values,kind,ty=5126):
    arr=np.asarray(values,{5126:'<f4',5123:'<u2',5125:'<u4'}[ty])
    assert np.all(np.isfinite(arr))
    rec=dict(bufferView=block(arr.tobytes()),count=len(arr),type=kind,componentType=ty)
    if kind=='VEC3':
        rec.update(min=arr.min(0).tolist(),max=arr.max(0).tolist())
    accessors.append(rec)
    return len(accessors)-1


for tex in textures:
    png=io.BytesIO()
    tex.save(png,format='PNG')
    images.append(dict(bufferView=block(png.getvalue()),mimeType='image/png'))

for c,chunks in groups.items():
    v,n,j,w,idx,uv=zip(*chunks)
    attrs=dict(POSITION=accessor(np.vstack(v),'VEC3'),NORMAL=accessor(np.vstack(n),'VEC3'),
               JOINTS_0=accessor(np.vstack(j),'VEC4',5123),WEIGHTS_0=accessor(np.vstack(w),'VEC4'))
    if c in (face,hair):
        attrs['TEXCOORD_0']=accessor(np.vstack(uv),'VEC2')
        pbr=dict(baseColorTexture=dict(index=(face,hair).index(c)),metallicFactor=0)
    else:
        pbr=dict(baseColorFactor=[x/255 for x in bytes.fromhex(c)]+[1],metallicFactor=0)
    name={gold:'Orbit.Metal',skin:'Orbit.Skin'}.get(c,c)
    materials.append(dict(name=name,pbrMetallicRoughness=pbr,doubleSided=True))
    offsets=np.cumsum([0]+[len(p) for p in v[:-1]])
    indices=np.concatenate([start+ix for start,ix in zip(offsets,idx)])
    primitives.append(dict(attributes=attrs,indices=accessor(indices,'SCALAR',5125),
                           material=len(materials)-1))

inv=np.tile(np.eye(4),(len(origins),1,1))
inv[:,3,:3]=-np.array(origins)
rig=dict(joints=list(range(len(origins))),inverseBindMatrices=accessor(inv,'MAT4'))
nodes.append(dict(mesh=0,skin=0,name='Melo'))
humanoid=dict(humanBones={name:dict(node=i) for name,i in joints.items() if not name.startswith('Orbit.')})
meta=dict(name='Melo',version='1.0',authors=['Orbit Pop'],licenseUrl='https://vrm.dev/licenses/1.0/')
vrm=dict(specVersion='1.0',meta=meta,humanoid=humanoid)
document=dict(asset=dict(version='2.0'),extensionsUsed=['VRMC_vrm'],extensions=dict(VRMC_vrm=vrm),
              scenes=[dict(nodes=[0,len(origins)])],scene=0,nodes=nodes,skins=[rig],
              meshes=[dict(primitives=primitives)],materials=materials,images=images,
              textures=[dict(source=i) for i in range(len(images))],
              buffers=[dict(byteLength=len(data))],bufferViews=views,accessors=accessors)
js=json.dumps(document,separators=(',',':')).encode()
js+=b' '*(-len(js)%4)
head=struct.pack('<4s4I',b'glTF',2,28+len(js)+len(data),len(js),0x4e4f534a)
Path('assets/Melo.vrm').write_bytes(head+js+struct.pack('<II',len(data),0x004e4942)+data)
