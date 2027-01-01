"""Calibration maths and update-prompt rules, run against the simulator."""
import subprocess,random,sys
random.seed(3); bad=0
def run(c):
    r=subprocess.run(['build/sim','/dev/null'],input='\n'.join(c)+'\n',text=True,capture_output=True); assert r.returncode==0 and not r.stderr,r.stderr[:800]; return r.stdout.split('\n')
def ck(n,c,x=''):
    global bad; bad+=not c; print('PASS' if c else 'FAIL',n,'' if c else x)
T=[(24,24),(296,24),(296,216),(24,216)]
# panels wired in different ways: normal, mirrored, axes swapped, slightly rotated
P={'normal':lambda x,y:(300+x*11.2,250+y*14.6),'mirrored':lambda x,y:(3900-x*11.2,3750-y*14.6),'swapped':lambda x,y:(300+y*14.6,3900-x*11.2),'skewed':lambda x,y:(300+x*11+y*.4,3700-y*14+x*.5)}
# current orientation -> landscape as the panel sees it: normal, upside down, portrait, portrait upside down
O=[lambda x,y:(x,y),lambda x,y:(319-x,239-y),lambda x,y:(319-y,x),lambda x,y:(y,239-x)]
for rot in range(4):
  w,h=(320,240) if rot<2 else (240,320); T=[(24,24),(w-24,24),(w-24,h-24),(24,h-24)]
  for n,f in P.items():
    raw=lambda x,y:f(*O[rot](x,y)); j=lambda:random.randint(-25,25)
    c=['ssid x',f'rot {rot}','start']
    for t in T: a,b=raw(*t); c.append(f'cal 1 {int(a)+j()} {int(b)+j()}')
    pts=[(10,10),(160,120),(w-10,h-10),(60,200)]; c+=['map %d %d'%tuple(map(int,raw(*p))) for p in pts]
    o=run(c)[-len(pts)-1:-1]; e=max(max(abs(int(l.split()[0])-p[0]),abs(int(l.split()[1])-p[1])) for l,p in zip(o,pts))
    ck(f'calibrate {n}, orientation {rot}: worst error {e}px',e<=5 and o[0].split()[2]=='0',o)
    r2=(rot+2)%4; w2,h2=(320,240) if r2<2 else (240,320); q=(30,50); o=run(c[:7]+[f'rot {r2}','map %d %d'%tuple(map(int,f(*O[r2](*q))))])[-2].split(); ck(' still right after rotating',abs(int(o[0])-q[0])<=5 and abs(int(o[1])-q[1])<=5,o)
o=run(['ssid x','start']+[f'cal 1 {x} {y}' for x,y in[(500,500),(3500,500),(900,3000),(500,3400)]]+['map 5 5']); ck('mismatched taps rejected, asks again',o[-2].startswith('-1 -1 1'),o[-2])
o=run(['ssid x','start','cal 1 500 500','skip 1','cal 1 0 0','map 5 5']); 
o=run(['ssid x','start','skip 1','calidle','map 5 5']); ck('keeps asking when never calibrated',o[-2].split()[2]=='1',o[-2])
o=run(['ssid x','hascal','start','skip 1','calidle','map 5 5']); ck('skips itself when untouched',o[-2].split()[2]=='0',o[-2])
s='a'*64; m=lambda v,f='f.bin',z='1330000',h=s:f'manifest {v}|{f}|{z}|{h}|Notes'
q=lambda *c:run(['calboot 0','ssid x','start',*c,'fw'])
ck('newer offered',q(m('1.4.1'))[-3][0]=='1' and q(m('1.10.0'))[-3][0]=='1'); ck('same or older ignored',q(m('1.4.0'))[-2].startswith('0 Up to date') and q(m('1.0.9'))[-3][0]=='0')
ck('bad manifests refused',all(q(x)[-3][0]=='0' for x in(m('1.2'),m('v1.4.9'),m('1.4.5','../x'),m('1.4.5',z='99999999'),m('1.4.5',h='zz'),'manifest <html>404')))
ck('waits, then installs by itself',q(m('1.4.5'))[-2][0]=='2' and q(m('1.4.5'),'skip 1')[-2][0]=='3'); ck('Update now',q(m('1.4.5'),'tap 90 180')[-2][0]=='3')
ck('Not now is not asked again the same day',q(m('1.4.5'),'tap 230 180','skip 60',m('1.4.5'))[-3][0]=='0'); ck('asked again next day',q(m('1.4.5'),'tap 230 180','skip 1500',m('1.4.5'))[-3][0]=='1'); ck('newer version still offered',q(m('1.4.5'),'tap 230 180',m('1.5.0'))[-3][0]=='1')
ck('rolled-back version not retried',q('tried 1.4.5',m('1.4.5'))[-3][0]=='0')
m5=m('1.4.5')
base=['calboot 0','ssid x','hascal']
for rot in range(4):
    X,Y=(90,(250,180)) if rot<2 else (60,(180,232)); x2,y=Y
    st=lambda *c:run(base+[f'rot {rot}','start',m5,*c,'page'])[-2].split()
    a,b=st(f'tap {X} {y}'),st(f'tap {x2} {y}'); ck(f'update buttons work, orientation {rot}',a[1]=='3' and b[1]=='0' and a[2]==b[2]=='0',(a,b))
    a=st(f'jitter {X} {y}'); ck(' with a shaky finger too',a[1]=='3',a)
    q=['q ads.test 1 192.168.1.5 2 3','q ok.test 1 192.168.1.5 0 3','skip 1']; nav=(lambda i:f'tap 20 {i*48+20}') if rot<2 else (lambda i:f'tap {i*48+20} 300')
    d=lambda *c:run(base+[f'rot {rot}','start',*q,nav(1),'tap 150 90',*c,'inlist'])[-2].split(); a=d(f"tap {60 if rot<2 else 40} {183 if rot<2 else 223}"); b=d(f"tap {150 if rot<2 else 120} {183 if rot<2 else 223}"); ck(' Allow and Block work in the log',a[0]=='1' and b[1]=='1',(a,b))
    g=lambda *c:run(base+['fast 0',f'rot {rot}','start','link',*c,'link'])[-2].split(); by=y; ck(' 60 fps mode: tried once, kept only when confirmed',g()[:2]==['1','0'] and g('skip 1','link')[:2]==['0','0'] and g(f'tap {X} {by}')[:2]==['1','2'] and g(f'tap {x2} {by}')[:2]==['0','1'],(g(),g('skip 1','link'),g(f'tap {X} {by}'),g(f'tap {x2} {by}')))
    c=base+[f'rot {rot}','start']+[f'q some{i}.example{i*7}.com {[1,28,65][i%3]} 192.168.1.{i%9+10} {[0,0,2,1][i%4]} 1' for i in range(80)]
    for name,pg in(('log',1),('top',2),('settings',4)):
        for v in(3,9,18):
            l=[x for x in run(c+[nav(pg),f'flick 120 200 {v}','page']) if x.startswith('flick')][0]; ok=l.endswith('bad 0ok') or l.endswith('bad 0'); ck(f' {name} at {v} px/frame: {l[7:]}',ok)
Z=base+['start','tap 20 216']; d1='drag 150 200 40'; o=run(Z+[d1,'tap 150 187']+['tap 240 120','cfg',d1,'tap 240 130','cfg','tap 20 15','page'])
ck('theme picked',any(x.startswith('3 0 ') for x in o),o[-6:]); ck('font picked',any(x.startswith('3 1 ') for x in o),o[-6:])
o=run(Z+[d1]*3+['tap 150 99','cfg','tap 150 99','cfg']); ck('"Colours look wrong" works',[x.split()[2] for x in o if x[:4]=='0 0 ']==['1','2'],o)
o=run(Z+['q ads.test 1 192.168.1.5 2 5']+[d1]*3+['tap 150 207','stats','tap 150 207','stats']); t=[x.split()[0] for x in o if ' log ' in x]; ck('reset statistics asks twice',t==['5','0'],t)
for th in range(8):
    for fo in range(5):
        o=run(base+[f'look {th} {fo}','rot %d'%(th%4),'start']+[f'q some{i}.example{i*7}.com 1 192.168.1.{i%9+10} {[0,2][i%2]} 1' for i in range(30)]+['page','tap 20 72' if th%4<2 else 'tap 72 300','flick 120 200 9','page']); 
        if not o[-2].split()[2]=='0': ck(f'theme {th} font {fo} draws cleanly',False,o[-2])
ck('all themes and fonts draw cleanly',True)
# readable: contrast of every text colour on what it is drawn on, as the 16-bit panel shows it
import re
src=open('src/ui.cpp').read(); 
def lum(c):
    v=[round((c>>16&255)/255*31)/31,round((c>>8&255)/255*63)/63,round((c&255)/255*31)/31]; v=[x/12.92 if x<=.04045 else((x+.055)/1.055)**2.4 for x in v]; return .2126*v[0]+.7152*v[1]+.0722*v[2]
def con(a,b): a,b=sorted((lum(a),lum(b))); return (b+.05)/(a+.05)
for n,c in re.findall(r'\{"(\w+)", +\{((?:0x\w+(?:, )?){15})\}\}',src):
    c=[int(x,16) for x in c.split(', ')]; w=min([(con(c[t],c[b]),t,b) for t in(5,6,12,13,14) for b in(0,1,4)]+[(con(c[5],c[2]),5,2),(con(c[6],c[3]),6,3)]+[(con(0xffffff,c[b]),'white',b) for b in(8,9,10,11)]); ck(f'{n}: lowest contrast {w[0]:.1f}',w[0]>=4.2,w)
print('FAILED:',bad); sys.exit(bad>0)
