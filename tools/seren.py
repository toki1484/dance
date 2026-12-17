"""Build Seren, an original skinned celestial stage costume and singer.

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
    plum = '#392345'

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

        stroke(eye((-83,405), (13,388), (76,401)), 12, '#a8678e')
        for k in range(-1, 2):
            u = 512+s*256+k*23
            stroke([(u-6, 694), (u+6, 675)], 6, '#ff7391')
        if frame == 2 or (s == 1 and frame == 3):
            stroke(eye((-95,597), (-15,541), (70,541), (119,574)), 23, plum)
            stroke(eye((98,564), (136,538)), 12, plum)
            continue

        polygon(eye((-109,569), (-71,491), (18,469), (100,506), (96,591),
                    (38,645), (-42,647), (-92,617)), '#fffdfd')
        # A dark limbal ring, violet reflected light and a luminous teal pool.
        iris = int(cx-10*s)
        ellipse(iris, 551, 92, 104, '#281a48')
        for j in range(-97, 98):
            dx = int(82*math.sqrt(1-(j/97)**2))
            t = np.clip((j+49)/126,0,1)
            col = tuple(int(a+(b-a)*t) for a,b in zip((40,31,84),(38,235,219)))
            draw.line((iris-dx,551+j,iris+dx,551+j),col)
        ellipse(iris, 537, 55, 72, '#1d2552')
        ellipse(iris, 566, 29, 28, '#164566')
        stroke([(iris-43,609), (iris-8,630), (iris+32,621)], 9, '#b1fff8')
        polygon(eye((-117,557), (-80,467), (-8,440), (84,453), (148,430), (122,478),
                    (148,478), (114,510), (122,568), (85,512), (12,477),
                    (-49,487), (-96,531)), plum)
        stroke(eye((-63,441), (-7,426), (48,425)), 5, '#ae6479')
        ellipse(iris-37, 504, 32, 31, 'white')
        ellipse(iris+35, 539, 11, 11, '#b3ebff')
        ellipse(iris-32, 578, 8, 9, '#ffbedf')
        glint(iris+42, 593, 24, '#fffde5')
    ellipse(508, 688, 8, 6, 'white')
    if frame in (0,3):
        stroke([(453,765),(499,790),(544,784),(574,762)], 13, '#7d394d')
        ellipse(516, 814, 14, 4, '#fffefa')
    else:
        polygon([(438,756),(511,763),(586,755),(561,821),(511,846),(463,822)], '#773248')
        polygon([(461,807),(512,792),(563,806),(536,830),(492,830)], '#ff91a2')
        polygon([(451,763),(509,769),(573,763),(531,780),(490,779)], '#fff5eb')
    return img.resize((512,512),Image.Resampling.LANCZOS)


def hair_ramp():
    y, x = np.ogrid[0:1:512j, -1:1:256j]
    stripe = .5+.5*np.cos(28*x+6*y)
    reflection = np.exp(-((y-.39+.055*x*x+.012*np.sin(9*x))/.032)**2)
    luminous = np.exp(-((x+.2)/.57)**2)
    tone = np.empty((512,256,3))
    for j, (base, tip) in enumerate(zip((172,129,232), (250,118,179))):
        tone[...,j] = (base+(tip-base)*smooth(.25,.92,y) +
                       (34+11*stripe)*luminous + 43*reflection*luminous -
                       24*abs(x)**4)
    return Image.fromarray(np.clip(tone,0,255).astype('uint8'))


atlas = Image.new('RGB', (1024, 1024))
for i in range(4):
    atlas.paste(expression(i), ((i%2)*512, (i//2)*512))
textures = [atlas, hair_ramp()]

# Rig. Secondary joints are separate from the human bone list.
nodes, joints, origins, groups = [], {}, [], defaultdict(list)
sides = ((-1,'right'), (1,'left'))
head, train, tail, ribbon = 'head', 'Orbit.skirt', 'Orbit.leftCurl', 'Orbit.rightCurl'
face = 'Orbit.Lumi.Expressions'
hair = 'Orbit.Hair'
skin = 'ffdfd4'
gold = 'ffc157'
cream = 'fffbef'
rose = 'ff598f'
peach = 'ffabc9'
berry = 'bc3469'
pastel = 'a3f8ef'
mint = '22d1c7'
teal = '197cad'
navy = '332462'
indigo = '543d91'
lilac = 'b0a3ff'
hose = '423366'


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
bone(ribbon,head,-10,141,-6)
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
    if c==hair and (b==tail or np.max(path[:,2])<9):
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
sweep(head,hair,[(0,159,-2,.1,.1),(0,157,-2,8,8),(0,152,-2,13,11),
                 (0,143,-4,13.7,12),(0,135,-5,11.5,9),(0,130,-4,6,4)],
      36,5)
for s,q in sides:
    gem(head,skin,s*11.6,139,0,2.3,3.4,1.4,12*s)
    gem(head,gold,s*13.2,136,1,1.1,1.1,1)
    pipe(head,gold,[(s*13.2,136,1),(s*13.5,133,1.5)],.22)
    star(head,mint,s*13.5,132,1.7,1.9)
    for k in range(4):
        t=k/3
        sweep(head,hair,[
            (s*3,158.2,-1,.4,.6),(s*(10+2*t),153,-3+6*t,3.3,4),
            (s*(12+1.5*t),141,-8+12*t,2.7,4.2),
            (s*(10+4*t),133,-9+11*t,3.1,4.6),
            (s*(9+7*t),128+3*t,-9+8*t,2.2,2.5),
            (s*(13+5*t),125+3.8*t,-7+8*t,.04,.06)],12)
    sweep(head,hair,[(4*s,157,2,2,2),(12*s,150,4,3.2,4),
                     (12.3*s,141,6,2.5,3.3),(11.5*s,135,6,1.5,2.4),
                     (14*s,130,7,.5,.8),(16*s,131,8,.05,.05)])
    sweep(head,hair,[(8*s,151,8,1,2),(11*s,144,8,1.7,1.7),
                     (10.4*s,138,9,.8,1),(11*s,132,10,.04,.05)])

# Overlapping bangs split above the line of the eyes.
for path in [
    [(-4,157,2,2,2),(-11,152,5,4,4),(-12.6,146,6,2,3),(-13.4,139,7,.03,.04)],
    [(-5,157,4,2,2),(-9,153,8,4,3),(-10,147,9,3.6,3),(-11.5,141.5,9,.1,.05)],
    [(-3,157,4,1.6,2),(-5.4,153,9,4.4,3.6),(-7,148,10,3,2.8),(-10,146,10,.05,.06)],
    [(-2,158,1,1.7,2),(-4,155,8,4,3),(-4,151,11,4,2.5),(-5,148,12,1.8,1.7),(-7.8,146.5,12,.08,.04)],
    [(4,157,3,1,2),(11,152,3,4,4),(12.3,147,5,3,3),(14,140,6,.04,.05)],
    [(1,158,1,2.2,2),(6,155,6,4.8,3.6),(9,149,9,3.9,3.4),(11,142,8,.05,.04)],
    [(1,158,3,1.4,1.5),(4,155,8,4,3.5),(7,149,10,2.8,3),(10.5,146.8,9,.06,.05)],
    [(-3,158,2,2,2),(0,155,8,4.6,3),(.6,150,11,4,3),(3,146,12,1.9,1.6),(5.2,145.5,12,.04,.05)],
    [(2,154,10,.2,.3),(-.8,149,13,1.9,1.7),(-.6,145,13,.92,1.1),(-1.4,142.7,12,.04,.04)]
]:
    sweep(head,hair,path,14,5)

# A fan of streaming locks on one side. The moving control joint is at the bow.
for k in range(7):
    swing=(k-3)*2.13
    depth=3*math.cos(k*1.4)
    end=77+9*math.cos(k*1.7)
    sweep(tail,hair,[(12.5,151,-5,.8,1.25),(19+swing*.4,154+depth,-10,4,4.3),
                     (26+swing*.7,146+depth,-14,4.3,5),(25+swing,129,-21+depth,4,4.2),
                     (28+swing+depth,111,-30+depth,3.9,4.3),(36+swing,98,-34+depth,3.6,4),
                     (36+swing,end+6,-36+depth,1.7,2.4),(30+swing,end,-35,.08,.06)],14,5)
for k in (-1,1):
    sweep(tail,hair,[(13,152,-6,.4,.5),(27+3*k,150,-10,1.62,1.3),
                     (31+4*k,136,-16,1.25,1.5),(28+3*k,117,-20,1,1.5),
                     (37+5*k,101,-27,1,1.2),(48+4*k,103,-27,.04,.04)])
bow(head,15.8,151,10.8,6.8)
for s in (-1,1):
    sweep(head,rose,[(15,151,11,.4,.4),(16+s*2,145,9,1.45,.54),
                     (18+s*3,140,9,1,.36),(19+s*4,136+2*s,9,.04,.04)])
pipe(head,gold,[(15.8,145,10),(16.3,139,10),(16.8,135,9)],.16)
star(head,gold,16.8,135,9,1.54)
# Filaments above the temple and two bright fringe glints.
sweep(head,hair,[(-1,156,3,.66,.7),(-7,159.5,-1,.63,.53),
                 (-14,156,-3,.47,.48),(-16,150,-3,.04,.04)])
gem(head,'ffe3f4',-7.1,151.1,13.2,1.05,.35,.21,24)
gem(head,'ffe3f4',-5.9,151.9,13.3,.45,.29,.21,24)
star(head,gold,-9.3,147.3,12.7,2.5)
star(head,cream,-11.5,145,12.9,1.5)
for s in (-1,1):
    pipe(head,gold,[(s*11,152,5),(s*8,155,9),(s*5,159.1,9),
                    (s*3,157.6,10),(0,161.4,10)],.49)
    pipe(head,gold,[(s*10.5,152,5),(s*6,154.6,10),(0,155,11)],.48)
    gem(head,cream,s*5,159.1,9,.86,.86,.86)
star(head,gold,0,158.7,11,3.8)
gem(head,mint,0,158.5,12.2,1.35,1.9,.9)
for s in (-1,1):
    sweep(ribbon,rose,[(-11,140,-5,1,1),(-17,131,-11,2,.36),
                       (-14+s*2,118,-21,2.9,.49),(-23+s*3,100,-31,2.5,.45),
                       (-29+s*6,95+6*s,-33,.08,.12)])

# Blended upper-body influences keep the layered collar and peplum together.
top=blend(lambda p:p[:,1], 'hips',(84,95,'spine'),(97,110,'chest'))
neck=blend(lambda p:p[:,1], 'chest',(120,125,'neck'),(126,134,head))
sweep(neck,skin,[(0,136,0,4,4),(0,130,0,3.6,3.8),
                 (0,124,0,4.3,4.8),(0,120,0,7,5)])
sweep(top,cream,[(0,124,0,4.4,4.2),(0,122,0,11,6),
                  (0,118,0,14,8),(0,111,.7,13.6,9.2),(0,102,0,11.4,8),
                  (0,94,0,10.4,7.8),(0,88,0,11.9,9)],32,5)
sweep(top,navy,[(0,107,0,13.2,9.7),(0,103,0,12.35,9.2),(0,96,0,10.85,8.3),
                 (0,91,0,12.1,9.2),(0,86,0,14,10.2)],32)
band(neck,navy,[(127,4.5,4.7),(124.9,4.8,5)],24)
band(neck,gold,[(125.6,4.9,5.1),(124.7,5,5.3)])
for s,q in sides:
    # Lapels, piping and tapered ribbon tails.
    sweep(top,mint,[(s*6,124,2,1.5,.6),(s*10,121,5,3.8,1.8),
                    (s*8.6,116,7,4.1,1.7),(s*5,110,10,2.8,1.1),(0,106,10,.05,.05)])
    pipe(top,gold,[(s*4,124,3.5),(s*8,121,7),(s*6,117,9),
                   (s*4,113,11),(0,109,11)],.5)
    sweep(top,rose,[(0,117,11,.7,.3),(s*2.6,113,12,2.2,.6),
                    (s*5,108,11,2.1,.5),(s*7,103,10,1.6,.3),
                    (s*9,103,10,.03,.03)])
    pipe(top,gold,[(s*12.3,107,4.8),(s*8,103,7.4),(s*6,96,7.1),(s*7,92,7.7)],.57)
    for k in range(3):
        gem(top,gold,s*3,103-4.5*k,9.1-.45*k,.86,.88,.54)
bow('chest',0,117,11.9,5.7)
gem('chest',gold,0,125.5,5.2,1.5,1.5,.57)
star('chest',mint,0,125.4,5.8,1.5)
for s in (-1,1):
    # A row of enamel stars on each curved lapel.
    star(top,cream,s*10.2,117,8.9,1.45)
    star(top,cream,s*8.7,114,9.9,1)
    for k in range(5):
        gem(top,cream,s*(10.3-.5*k),104-2.63*k,6+.24*k,.48,.48,.48,cols=8)
band(top,berry,[(93,12.3,9.1),(89,14.5,10.3)])
band(top,rose,[(92.8,12.5,9.7),(90,14.2,10.4)])
star(top,gold,0,91,10.6,3.2)
gem(top,mint,0,91,11.7,1,1.4,.7)

# A layered bell skirt. Trim follows the same fluted profile as its underskirt.
dress=blend(lambda p:-p[:,1],'hips',(-90,-84,train))
def flounce(bands,folds,depth=.85):
    a=np.arange(160)[None,:]*TAU/160
    for (y0,r0,f0,s0,_),(y1,r1,f1,s1,c) in zip(bands,bands[1:]):
        u=np.linspace(0,1,5)[:,None]
        wave=np.cos(a*folds)
        radius=r0+(r1-r0)*u+(f0+(f1-f0)*u)*wave
        height=y0+(y1-y0)*u+(s0+(s1-s0)*u)*wave
        surface(dress,c,np.stack([radius*np.sin(a),height,depth*radius*np.cos(a)],axis=2))

flounce([(86,13,0,0,None),(70,23,.8,.2,peach),(65,26,1.2,.6,cream),
         (61,28,1.4,1.1,peach),(59,28.4,1.4,1.15,cream),(58,27,1.4,1.1,lilac)],20)
flounce([(89.8,12,0,0,None),(79,19,.5,.1,indigo),(70,25.6,1.4,.3,navy),
         (68.8,26.9,1.75,.36,gold),(65.1,28.5,2,.45,navy),
         (63,29.2,2,.6,pastel),(61.8,28.3,2,.6,teal)],16)
flounce([(90,14.1,0,0,None),(85,18.6,.6,.3,cream),(81,22.6,.8,.7,cream),
         (76.2,26.2,.8,1.6,mint),(75,26.9,.8,1.65,gold),
         (73,27.6,.85,1.75,cream),(72.3,27.65,.85,1.75,pastel)],8)
for k in range(8):
    a=k*TAU/8
    # Pearls and a gold accent above each scallop.
    for offset in (-1,1):
        u=a+.16*offset
        gem(train,cream,25.85*math.sin(u),78,22*math.cos(u),.57,.57,.57,cols=8)
    star(train,gold,26.4*math.sin(a),79,22.4*math.cos(a),1.42)
for k in range(16):
    a=k*TAU/16
    gem(train,cream,30.1*math.sin(a),67.5,25.65*math.cos(a),.72,.72,.72,cols=8)
for s,q in sides:
    sweep(train,indigo,[(s*12,88,-2,3,2),(s*17,77,-11,8,1.5),
                        (s*24,62,-17,6,1),(s*29,53,-16,4,.8),(s*26,45,-12,.04,.02)])
    sweep(train,mint,[(s*12,87,-1,1,1),(s*19,77,-9,4,1.6),
                      (s*26,64,-15,3,1),(s*29,56,-13,1.9,.4),(s*30,50,-9,.04,.05)])
    for k in range(3):
        a=s*(k+.5)*TAU/16
        star(train,gold,27*math.sin(a),66.2,23*math.cos(a),1.7)
    # Two draped chains set into the apron just below the belt.
    def chain(t):
        a=s*t*1.25
        u=.18+.82*math.sin(math.pi*t)
        wave=math.cos(a*8)*u
        radius=15.16+5.4*u+.64*wave
        return (radius*math.sin(a),90-6*u+.41*wave,.85*radius*math.cos(a))
    pipe(dress,gold,[chain(u) for u in np.linspace(0,1,18)],.37)
    x,y,z=chain(.5)
    star(dress,rose,x,y-1,z+1.1,1.55)

for s,q in sides:
    upper,lower,hand = [q+name for name in ('UpperArm','LowerArm','Hand')]
    arm=blend(lambda p:abs(p[:,0]),'chest',(9,18,upper),(31,41,lower),(53,57,hand))
    def sleeve(c,ctrl,cols=14):
        sweep(arm,c,[(s*x,119,z,r,d) for x,z,r,d in ctrl],cols)
    # The arm is a continuous sweep through both joints, with a glove overlay.
    sleeve(skin,[(11,0,4.2,4.8),(17,0,4,4.5),(27,0,3.3,3.5),(34,0,2.9,2.9),
                 (36,-.3,2.85,2.95),(41,0,3,2.7),(49,0,2.6,2.2),(55,0,2.1,1.8)])
    sleeve(cream,[(10,0,2.6,2.4),(14,0,6.2,6.32),(19,.1,6.65,6.65),(23,0,5.67,5.56),(24,0,4,4)],20)
    sleeve(gold,[(20.6,0,6.7,6.7),(22,0,6.38,6.38)])
    sleeve(mint,[(22,0,6.38,6.38),(24.7,0,5.4,5.4),(25,0,4,4)])
    sleeve(cream,[(24.5,0,4,4),(26.5,0,5.4,5.4),(26.8,0,5.4,5.4),(26.8,0,3.2,3.2)])
    sleeve(navy,[(39,0,3.35,3.4),(44,0,3.2,3.2),(53,0,2.6,2.1),(55,0,2.4,2)])
    sleeve(gold,[(39,0,3.5,3.5),(40.2,0,3.5,3.5)])
    sleeve(rose,[(51,0,3.7,3.5),(53,0,3.8,3.5)])
    sleeve(cream,[(53,0,3.2,3.4),(55,0,4.3,4.3)])
    star(lower,gold,s*52,119,3.6,2.2)
    # Palm, opposing thumb, and four slightly curved fingers of unequal length.
    sleeve(cream,[(53,0,2,1.6),(56,0,2.7,1.8),(60,.2,3.4,1.7),(62,.3,3,1.45),(62.6,.3,1.1,1)])
    for k,(length,angle) in enumerate([(5.9,1.35),(6.4,.34),(5.7,-.77),(4.4,-1.25)]):
        y=121.35-1.57*k
        sweep(hand,cream,[(s*61,y,.3,.93,1.1),(s*(62+.4*length),y+.39*angle,.65,.8,.86),
                          (s*(62+.91*length),y+angle,1+.35*k,.64,.69),
                          (s*(62+length),y+angle,1.1+.35*k,.07,.06)],8,3)
    sweep(hand,cream,[(s*56,120,.9,1.2,.7),(s*58,121.4,1.3,1.5,1.1),
                      (s*60,123,2,1,1),(s*62,124.5,2.7,.78,.79),(s*62.5,124.8,2.7,.07,.07)],10)

    thigh,shin,foot=[q+name for name in ('UpperLeg','LowerLeg','Foot')]
    leg=blend(lambda p:-p[:,1],thigh,(-50,-39,shin),(-12,-6,foot))
    x=s*7
    def stocking(c,ctrl,cols=18):
        sweep(leg,c,[(x,y,z,w,d) for y,z,w,d in ctrl],cols)
    stocking(hose,[(82,0,6.8,7.3),(72,0,7.9,7.8),(61,.6,6.7,6.65),(51,1,5.15,5.1),
                   (44,1,4.48,4.7),(41,.45,4.3,4.5),(33,-.6,4.75,5.1),
                   (24,-.65,4.1,4.3),(15,-.1,3.2,3.2),(9,0,2.95,3)])
    stocking(cream,[(34,-.5,5.7,5.9),(32,-.5,5.8,6.2),(21,-.65,4.8,5),
                    (12,.3,4.3,4.5),(8,1.5,4.5,5.5),(6,2,4.3,6)])
    stocking(gold,[(35.2,-.5,4.5,4.8),(35.1,-.5,5.6,5.9),(33.9,-.5,5.8,6.1)])
    stocking(mint,[(34,-.5,5.85,6.1),(31,-.5,6,6.35),(30,-.5,5.8,6.25)])
    stocking(navy,[(15,0,4.85,5),(11,.2,4.6,4.9),(7,1,4.7,5.8)])
    stocking(rose,[(17,.15,5.05,5.25),(14,.15,5,5.4)])
    for k in range(3):
        v=19.5+3.6*k
        for direction in (-1,1):
            pipe(shin,gold,[(x-2.5,v+1.15*(1-direction),4.3+.15*k),
                            (x,v+1.15,5+.2*k),
                            (x+2.5,v+1.15*(1+direction),4.4+.25*k)],.33)
    bow(shin,x,15.7,5,3.6)
    # Shaped heels, soles and rounded toecaps.
    def shoe(c,profile):
        angle=np.arange(32)[None,:]*TAU/32
        y,w,front,back=np.array(profile).T[:,:,None]
        z=(front+back)/2+(front-back)/2*np.cos(angle)
        # Broad toe box and tucked heel.
        xx=x+w*np.sin(angle)*(1+.14*np.cos(angle))
        surface(foot,c,np.stack(np.broadcast_arrays(xx,y,z),axis=-1))
    shoe(navy,[(13,4.44,4.7,-4.5),(10,4.72,7,-5),(8,4.94,10,-5.2),
               (7.1,5.05,13.8,-5.25),(5.5,5.23,16,-5.5),(3,5.5,16.5,-5.6)])
    shoe(gold,[(3.3,5.55,16.55,-5.65),(2.3,5.57,16.6,-5.68)])
    shoe(rose,[(2.3,5.57,16.6,-5.68),(1.9,5.7,16.8,-5.8),(.3,5.7,16.8,-5.8),
               (.1,5.4,16.6,-5.5),(.1,.02,5.6,5.5)])
    pipe(foot,rose,[(x-4.88,5.7,7.4),(x-3.6,8.5,8.2),(x,9.8,8.6),
                    (x+3.6,8.5,8.2),(x+4.88,5.7,7.4)],.88,Y)
    star(foot,gold,x,9.7,9.52,2.16)
    gem(foot,mint,x,9.65,10.2,.69,.89,.47)
    pipe(foot,cream,[(x-4.1,4.1,12),(x-2.75,6.25,13),(x,7.32,13.6),
                     (x+2.75,6.25,13),(x+4.1,4.1,12)],.49,Y)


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
nodes.append(dict(mesh=0,skin=0,name='Seren'))
humanoid=dict(humanBones={name:dict(node=i) for name,i in joints.items() if not name.startswith('Orbit.')})
meta=dict(name='Seren',version='1.0',authors=['Orbit Pop'],licenseUrl='https://vrm.dev/licenses/1.0/')
vrm=dict(specVersion='1.0',meta=meta,humanoid=humanoid)
document=dict(asset=dict(version='2.0'),extensionsUsed=['VRMC_vrm'],extensions=dict(VRMC_vrm=vrm),
              scenes=[dict(nodes=[0,len(origins)])],scene=0,nodes=nodes,skins=[rig],
              meshes=[dict(primitives=primitives)],materials=materials,images=images,
              textures=[dict(source=i) for i in range(len(images))],
              buffers=[dict(byteLength=len(data))],bufferViews=views,accessors=accessors)
js=json.dumps(document,separators=(',',':')).encode()
js+=b' '*(-len(js)%4)
head=struct.pack('<4s4I',b'glTF',2,28+len(js)+len(data),len(js),0x4e4f534a)
Path('assets/Seren.vrm').write_bytes(head+js+struct.pack('<II',len(data),0x004e4942)+data)
