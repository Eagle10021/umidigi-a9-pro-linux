# Writes the lettering as 4-bit coverage into a C header: masks.py FONT OUT NAME [LINE BELOW]
import sys, numpy as np
from PIL import Image, ImageDraw, ImageFont
F=sys.argv[1]; K=8                     # K/2 samples a pixel each way at 1080 wide
def font(size,w): f=ImageFont.truetype(F,int(size*K)); f.set_variation_by_axes([w]); return f
name=sys.argv[3].upper(); below=(sys.argv[4] if len(sys.argv)>4 else "MAINLINE LINUX").upper(); size=84
while font(size,900).getlength(name)/K>350: size-=1      # a long name gets smaller letters
big,small=font(size,900),font(13,700); out=[]
def save(tag,im,x0,y0):
    a=np.asarray(im.resize((im.width*2//K,im.height*2//K),Image.LANCZOS)); a=np.round(a/255*15).astype(np.uint8)
    if a.shape[1]%2: a=np.pad(a,((0,0),(0,1)))
    b=(a[:,::2]<<4|a[:,1::2]).ravel(); out.append(f"/* {a.shape[1]} x {a.shape[0]}, two pixels a byte */\n#define {tag}_W {a.shape[1]}\n#define {tag}_H {a.shape[0]}\n#define {tag}_X {x0*2}\n#define {tag}_Y {y0*2}\nstatic const unsigned char {tag.lower()}_px[] = {{\n"+"\n".join("\t"+",".join(map(str,b[i:i+32]))+"," for i in range(0,len(b),32))+"\n};\n")
W,CX,CY=540,270,555
im=Image.new("L",(W*K,100*K)); d=ImageDraw.Draw(im); oy=CY-25; bx=d.textlength(name,font=big)/K
d.text((CX*K,(CY+26-oy)*K),name,font=big,fill=255,anchor="mm")
P=lambda p:[(x*K,(y-oy)*K) for x,y in p]
k=size/84; e=d.textlength('E',font=big)/K; top=CY+26-29*k; l=CX-bx/2
if name[0]=="E": d.polygon(P([(l+e*.36,top+20*k),(l+e*.36+13*k,top+20*k),(l+e*.36,top+33*k)]),fill=0)      # cut corners
for i,c in enumerate(name):
    if c=="L": x=l+d.textlength(name[:i],font=big)/K+4*k; d.polygon(P([(x-1,top-3),(x+15*k,top-3),(x-1,top+13*k)]),fill=0)
save("NAME",im,0,oy)
im=Image.new("L",(W*K,24*K)); d=ImageDraw.Draw(im); oy=CY+60; t=below; g=8.4; ws=[d.textlength(c,font=small)/K for c in t]; x=CX-(sum(ws)+g*(len(t)-1))/2
for c,w in zip(t,ws): d.text((x*K,(CY+72-oy)*K),c,font=small,fill=255,anchor="lm"); x+=w+g
save("SUB",im,0,oy)
out.append(f"#define NAME_HALF {bx:.2f}f\t/* half its width, in pixels */\n")
open(sys.argv[2],"w").write("/* Lettering of the start animation, made by masks.py from the font Outfit (OFL) */\n"+"\n".join(out))
