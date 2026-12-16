"""Build Lumi, a segmented humanoid, and the game's display type atlas."""
import json, struct, math
import numpy as np
from PIL import Image, ImageDraw, ImageFont
from collections import defaultdict

img=Image.new('L',(1024,512))
draw=ImageDraw.Draw(img)
font=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf',48)
for i in range(32,127):
    draw.text((i%16*64+32,i//16*64+48),chr(i),255,font,anchor="ms",stroke_width=1)
img.save('assets/type.png')

nodes=[]; bones={}; points=[]; groups=defaultdict(list)
def bone(name,parent,x,y,z=0):
    i=len(nodes)
    bones[name]=dict(node=i)
    p=np.array([x,y,z])/100
    points.append(p)
    if parent:
        k=bones[parent]['node']
        nodes[k].setdefault('children',[]).append(i)
        p=p-points[k]
    nodes.append(dict(name=name,translation=p.tolist()))
bone('hips',None,0,70)
bone('spine','hips',0,79)
bone('chest','spine',0,89)
bone('neck','chest',0,103)
bone('head','neck',0,108)
for s,q in [(1,'left'),(-1,'right')]:
    for a,b,x,y,z in [('UpperArm','chest',13,98,0),('LowerArm',q+'UpperArm',33,98,0),('Hand',q+'LowerArm',51,98,0),('UpperLeg','hips',7,69,0),('LowerLeg',q+'UpperLeg',7,39,1),('Foot',q+'LowerLeg',7,8,0)]:
        bone(q+a,b,s*x,y,z)
ink='261948'; jade='12cbc5'; mint='65fff0'; milk='fffaff'; pink='ff387d'; skin='ffdbbf'; gold='ffcf34'
def ball(b,c,x,y,z,w,h,d,angle=0):
    r=math.radians(angle)
    R=np.array([[math.cos(r),-math.sin(r),0],[math.sin(r),math.cos(r),0],[0,0,1]])
    v=[]; ix=[]
    for i in range(13):
        a=math.pi*i/12
        for j in range(20):
            t=math.pi*j/10
            p=np.array([math.sin(a)*math.cos(t),math.cos(a),math.sin(a)*math.sin(t)])
            size=np.array([w,h,d])
            v.append(((R@(p*size)+[x,y,z])/100,R@(p/size)))
            if i<12:
                k=i*20+j;l=i*20+(j+1)%20
                ix.extend([k,l,k+20,l,l+20,k+20])
    groups[c].append((bones[b]['node'],v,ix))
def head(*args):ball('head',*args)
head(jade,0,130,-4,25,26,22)
head(skin,0,124,2,22,20,19)
head(mint,0,141,3,23,14,19)
for s,q in [(1,'left'),(-1,'right')]:
    head(jade,s*19,125,10,5,19,6,s*8)
    head(ink,s*8,124,19,4.7,6.9,2.2)
    head('7048c9',s*8,122,20.2,3.5,4.4,1.5)
    head(milk,s*8-1,126,21,1.6,1.8,1)
    head(milk,s*8+1,121,21.5,.8,.9,.6)
    head(ink,s*9,129,20,5.3,1,.9,s*14)
    head('ff9799',s*13,118,16.6,3,1.3,1.3)
    head(jade,s*11,139,18,7,12,4,s*32)
    head(ink,s*23,125,0,5,10,10)
    head(pink,s*25,125,1,4,8,9)
    head(gold,s*25,127,9,2,4,2)
    head(jade,s*20,146,-6,11,11,12)
    head(mint,s*20,149,-5,10,8,11)
    head(pink,s*18,141,6,11,2,3,-s*38)
    head(milk,s*13,150,14,5,1,1,-s*28)
    a=q+'UpperArm';l=q+'LowerArm'
    ball(a,skin,s*24,98,0,12,4,4)
    ball(a,milk,s*16,98,0,7,7,7)
    ball(a,pink,s*21,98,0,2,6,6)
    ball(l,ink,s*41,98,0,11,5,5)
    ball(l,mint,s*47,98,0,2,5.5,5.5)
    ball(q+'Hand',skin,s*54,98,0,6,4,4)
    ball(q+'UpperLeg',skin,s*7,53,0,5.7,19,5.7)
    ball(q+'LowerLeg',ink,s*7,25,0,5,18,5)
    ball(q+'LowerLeg',pink,s*7,37,0,5.4,2,5.4)
    ball(q+'Foot',milk,s*7,7,4,6,6,10)
    ball(q+'Foot',jade,s*7,3,4,6.3,3,10.5)
    ball(q+'Foot',pink,s*7,10,9,5,2,4)
head(mint,-1,140,20,6,12,4,-24)
head(ink,0,115,19,2.6,2,1)
head(pink,0,114,19.5,2,1,.9)
ball('neck',skin,0,104,0,5,8,5)
ball('chest',milk,0,91,0,14,14,10)
ball('chest',ink,0,99,6,12,4,5)
ball('chest',pink,0,93,10,3,8,2)
ball('chest',gold,0,98,11,3,3,2)
ball('spine',ink,0,80,0,12,10,9)
ball('hips',mint,0,76,0,13,3,11)
for i in range(14):
    a=i*math.pi/7
    for y,w,c in [(64,15,pink),(66,14,ink)]:
        ball('hips',c,w*math.sin(a),y,w*.8*math.cos(a),5,8 if y==66 else 4,5,math.sin(a)*33)
data=bytearray();views=[];acc=[];prims=[];mats=[]
def buf(vals,kind,ty=5126):
    ar=np.array(vals,{5126:'<f4',5123:'<u2',5125:'<u4'}[ty])
    views.append(dict(buffer=0,byteOffset=len(data),byteLength=ar.nbytes))
    data.extend(ar.tobytes());data.extend(bytes(-len(data)%4))
    rec=dict(bufferView=len(views)-1,count=len(ar),type=kind,componentType=ty)
    if kind=='VEC3':
        rec.update(min=ar.min(0).tolist(),max=ar.max(0).tolist())
    acc.append(rec)
    return len(acc)-1
for c,items in groups.items():
    P=[];N=[];J=[];I=[]
    for j,v,ix in items:
        I.extend(np.array(ix)+len(P))
        for p,n in v:
            P.append(p);N.append(n/np.linalg.norm(n));J.append([j,0,0,0])
    attrs=dict(POSITION=buf(P,'VEC3'),NORMAL=buf(N,'VEC3'),JOINTS_0=buf(J,'VEC4',5123),WEIGHTS_0=buf([[1,0,0,0]]*len(P),'VEC4'))
    prims.append(dict(attributes=attrs,indices=buf(I,'SCALAR',5125),material=len(mats)))
    rgb=[x/255 for x in bytes.fromhex(c)]
    mats.append(dict(pbrMetallicRoughness=dict(baseColorFactor=rgb+[1],metallicFactor=0)))
inv=[]
for p in points:
    m=np.eye(4);m[:3,3]=-p;inv.append(m.T.flatten())
skin=dict(joints=list(range(len(points))),inverseBindMatrices=buf(inv,'MAT4'))
nodes.append(dict(mesh=0,skin=0))
vrm=dict(specVersion='1.0',meta=dict(name='Lumi',authors=['Orbit Pop'],licenseUrl='https://vrm.dev/licenses/1.0/'),humanoid=dict(humanBones=bones))
doc=dict(asset=dict(version='2.0'),extensionsUsed=['VRMC_vrm'],extensions=dict(VRMC_vrm=vrm),nodes=nodes,meshes=[dict(primitives=prims)],skins=[skin],scene=0,scenes=[dict(nodes=[0,len(points)])],materials=mats,buffers=[dict(byteLength=len(data))],bufferViews=views,accessors=acc)
js=json.dumps(doc).encode();js+=b' '*(-len(js)%4)
with open('assets/Lumi.vrm','wb') as f:
    f.write(struct.pack('<4s4I',b'glTF',2,28+len(js)+len(data),len(js),0x4e4f534a)+js+struct.pack('<II',len(data),0x004e4942)+data)

icon=Image.new('RGBA',(256,256))
draw=ImageDraw.Draw(icon)
draw.rounded_rectangle((0,0,255,255),radius=54,fill='#211644')
draw.ellipse((40,40,216,216),outline='#ff438d',width=37)
draw.ellipse((40,32,216,206),outline='#48ffe3',width=34)
draw.polygon([(186,13),(201,47),(239,61),(201,73),(186,110),(172,73),(135,61),(172,47)],'#ffde56')
draw.polygon([(115,77),(128,109),(161,122),(128,136),(115,168),(102,136),(71,122),(102,109)],'white')
icon.save('assets/orbit.ico')
