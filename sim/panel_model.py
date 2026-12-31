"""Minimal ST7789 model (datasheet: MADCTL 36h, LCMCTRL C0h, CASET/RASET, INVON/OFF, SWRESET). Plays the logged display traffic."""
import re,sys,os,random
from PIL import Image
class ST:
    def __init__(s): random.seed(1); s.g=[[random.randrange(65536) for _ in range(240)] for _ in range(320)]; s.reset(); s.on=False
    def reset(s): s.mad=0; s.lcm=0x2C; s.inv=False; s.on=False; s.sleep=True; s.bits=18; s.x=(0,239); s.y=(0,319); s.cmd=None; s.a=[]; s.half=None
    # LCMCTRL bits invert the matching MADCTL bits; 0Ch is what working ST7789 setups use, so XMX=1 / XBGR=0 is "normal".
    def eff(s): l=s.lcm; m=s.mad; return ((m>>5&1)^(l>>1&1), (m>>6&1)^(l>>3&1)^1, (m>>7&1)^(l>>6&1))   # MV MX MY
    def c(s,v):
        if v==0x01: s.reset()
        if v==0x11: s.sleep=False
        if v==0x29: s.on=True
        if v in(0x20,0x21): s.inv=v==0x21
        s.cmd=v; s.a=[]
        if v==0x2C: s.px,s.py=s.x[0],s.y[0]; s.half=None
    def w(s,p):
        mv,mx,my=s.eff(); W,H=(320,240) if mv else (240,320); x,y=(s.py,s.px) if mv else (s.px,s.py)
        if mx: x=239-x
        if my: y=319-y
        if 0<=x<240 and 0<=y<320: s.g[y][x]=p
        s.px+=1
        if s.px>min(s.x[1],W-1):
            s.px=s.x[0]; s.py+=1
            if s.py>min(s.y[1],H-1): s.py=s.y[0]
    def d(s,b):
        if s.cmd==0x2C:
            for v in b:
                if s.half is None: s.half=v
                else: s.w(s.half<<8|v); s.half=None
            return
        s.a+=b; a=s.a
        if s.cmd==0x36: s.mad=a[0]
        if s.cmd==0x3A: s.bits=a[0]
        if s.cmd==0xC0: s.lcm=a[0]
        if s.cmd in(0x2A,0x2B) and len(a)>=4:
            r=(a[0]<<8|a[1],a[2]<<8|a[3])
            if s.cmd==0x2A: s.x=r
            else: s.y=r
    def img(s):
        im=Image.new('RGB',(240,320)); sw=(s.mad>>3&1)^(s.lcm>>5&1)^1   # panel is wired BGR
        f=lambda p:(lambda c:c[::-1] if sw else c)(((p>>11)*255//31,(p>>5&63)*255//63,(p&31)*255//31))
        im.putdata([f(p^0xFFFF if s.inv else p) for r in (s.g[::-1] if s.lcm&1 else s.g) for p in r]); return im   # XGS reverses the gate scan
out=[]; st=None; name=None
for l in open(sys.argv[1],errors='replace'):
    m=re.match(r'~([NCDR])(.*?)\r?$',l)
    if not m: continue
    k,v=m.groups()
    if k=='N':
        if st: assert not st.sleep and st.on and st.bits&7==5; out.append((name,st.img(),st.eff()))
        st=ST(); name=v
    elif k=='C': st.c(int(v,16))
    elif k=='D': st.d(list(bytes.fromhex(v)))
    else:
        d,b,n=map(int,v.split()); [st.d(list(d.to_bytes(4,'little')[:b//8])) for _ in range(n)]
S=Image.new('RGB',(len(out)*260+20,360),(245,197,24))
for i,(n,im,e) in enumerate(out): S.paste(im,(20+i*260,20)); im.save(f'build/model-{n}.png'); print(n,'MV,MX,MY =',e)
S.save('build/model.png')

d={n:im for n,im,e in out}; L=d['landscape']   # base (bx,by) -> physical pixel, from the landscape wiring known to be right on the real board
def ink(im,x,y): return sum(im.getpixel((x,y)))>400
from PIL import ImageChops
ph=lambda bx,by:(239-by,bx)
o={'landscape':lambda x,y:(x,y),'landscape-flipped':lambda x,y:(319-x,239-y),'portrait':lambda x,y:(319-y,x),'portrait-flipped':lambda x,y:(y,239-x),'boot-type-C':lambda x,y:(x,y),'C-portrait':lambda x,y:(319-y,x)}
bad=0
for n,f in o.items():
    w=320 if 'portrait' not in n else 240; h=560-w; im=d[n]; up=Image.new('RGB',(w,h)); up.putdata([im.getpixel(ph(*f(x,y))) for y in range(h) for x in range(w)]); up.save(f'build/up-{n}.png')
    ref=Image.open(f'build/ref-{w}.ppm'); ok=max(max(c) for c in ImageChops.difference(up,ref).getextrema())<9; bad+=not ok; print('PASS' if ok else 'FAIL','model shows',n,'upright and where touch expects it')
sys.exit(bad>0)
