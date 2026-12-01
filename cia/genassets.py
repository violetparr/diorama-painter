# Makes cia/icon.png, cia/banner.png and cia/banner.wav (needs Pillow).
import math, struct, wave
from PIL import Image, ImageDraw, ImageFont, ImageFilter
import os
out=os.path.dirname(os.path.abspath(__file__))+'/'
def scene(w,h,s):
    im=Image.new('RGB',(w,h))
    d=ImageDraw.Draw(im)
    for y in range(h):  # sky
        t=y/h; c=tuple(int(a+(b-a)*t) for a,b in zip((76,150,236),(255,222,170)))
        d.line([(0,y),(w,y)],fill=c)
    # sun
    d.ellipse([w*0.68,h*0.12,w*0.68+h*0.28,h*0.12+h*0.28],fill=(255,236,150))
    # far hills
    pts=[(0,h)]+[(x,h*0.55+h*0.08*math.sin(x/w*7)) for x in range(0,w+1)]+[(w,h)]
    d.polygon(pts,fill=(92,127,168))
    pts=[(0,h)]+[(x,h*0.68+h*0.07*math.sin(x/w*11+1)) for x in range(0,w+1)]+[(w,h)]
    d.polygon(pts,fill=(70,150,80))
    d.rectangle([0,h*0.84,w,h],fill=(46,120,52))
    # grass blades
    for i in range(0,w,max(2,int(3*s))):
        bh=h*(0.08+0.06*((i*37)%7)/7)
        d.line([(i,h*0.86),(i+(i%5-2)*s,h*0.86-bh)],fill=(93,187,74),width=max(1,int(s)))
    return im
# icon 48x48
ic=scene(48,48,1)
d=ImageDraw.Draw(ic)
d.ellipse([30,26,40,36],fill=(216,52,59)); d.ellipse([33,29,37,33],fill=(255,212,71))
d.line([(35,36),(35,46)],fill=(46,107,52),width=2)
# brush diagonal
d.line([(6,40),(22,14)],fill=(122,75,42),width=3); d.polygon([(20,17),(25,9),(26,14)],fill=(242,166,90))
mask=Image.new('L',(48,48),0); ImageDraw.Draw(mask).rounded_rectangle([0,0,47,47],radius=8,fill=255)
icon=Image.new('RGBA',(48,48),(0,0,0,0)); icon.paste(ic,(0,0),mask); icon.save(out+'icon.png')
# banner 256x128
b=scene(256,128,2).convert('RGBA')
d=ImageDraw.Draw(b)
def font(sz):
    for p in ['/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf','DejaVuSans-Bold.ttf']:
        try: return ImageFont.truetype(p,sz)
        except OSError: pass
    return ImageFont.load_default(size=sz)
f=font(26); f2=font(13)
for dx,dy in [(2,2)]: d.text((14+dx,14+dy),"Diorama",font=f,fill=(30,40,70))
d.text((14,14),"Diorama",font=f,fill=(255,255,255))
d.text((16,46),"PAINTER  3D",font=f2,fill=(255,244,214))
b.save(out+'banner.png')
# banner jingle: soft 3-note chime, 16-bit mono 22050 Hz, 1.6 s
sr=22050; n=int(sr*1.6); data=[]
notes=[(659.25,0.0),(783.99,0.18),(1046.5,0.36)]
for i in range(n):
    t=i/sr; v=0
    for fq,st in notes:
        if t>=st:
            tt=t-st; v+=0.28*math.sin(2*math.pi*fq*tt)*math.exp(-tt*3.2)*(1-math.exp(-tt*200))
    data.append(int(max(-1,min(1,v))*32000))
w=wave.open(out+'banner.wav','wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(sr)
w.writeframes(struct.pack('<%dh'%n,*data)); w.close()
