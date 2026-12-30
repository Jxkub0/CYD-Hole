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
for flip in(0,1):
  for n,f in P.items():
    raw=(lambda x,y:f(319-x,239-y)) if flip else f; j=lambda:random.randint(-25,25)
    c=['ssid x']+(['flip']if flip else[])+['start']
    for t in T: a,b=raw(*t); c.append(f'cal 1 {int(a)+j()} {int(b)+j()}')
    pts=[(10,10),(160,120),(310,230),(60,200)]; c+=['map %d %d'%tuple(map(int,raw(*p))) for p in pts]
    o=run(c)[-len(pts)-1:-1]; e=max(max(abs(int(l.split()[0])-p[0]),abs(int(l.split()[1])-p[1])) for l,p in zip(o,pts))
    ck(f'calibrate {n}{" upside down" if flip else ""}: worst error {e}px',e<=5 and o[0].split()[2]=='0',o)
o=run(['ssid x','start']+[f'cal 1 {x} {y}' for x,y in[(500,500),(3500,500),(900,3000),(500,3400)]]+['map 5 5']); ck('mismatched taps rejected, asks again',o[-2].startswith('-1 -1 1'),o[-2])
o=run(['ssid x','start','cal 1 500 500','skip 1','cal 1 0 0','map 5 5']); 
o=run(['ssid x','start','skip 1','calidle','map 5 5']); ck('keeps asking when never calibrated',o[-2].split()[2]=='1',o[-2])
o=run(['ssid x','hascal','start','skip 1','calidle','map 5 5']); ck('skips itself when untouched',o[-2].split()[2]=='0',o[-2])
s='a'*64; m=lambda v,f='f.bin',z='1330000',h=s:f'manifest {v}|{f}|{z}|{h}|Notes'
q=lambda *c:run(['calboot 0','ssid x','start',*c,'fw'])
ck('newer offered',q(m('1.2.1'))[-3][0]=='1' and q(m('1.10.0'))[-3][0]=='1'); ck('same or older ignored',q(m('1.2.0'))[-2].startswith('0 Up to date') and q(m('1.0.9'))[-3][0]=='0')
ck('bad manifests refused',all(q(x)[-3][0]=='0' for x in(m('1.2'),m('v1.2.0'),m('1.2.5','../x'),m('1.2.5',z='99999999'),m('1.2.5',h='zz'),'manifest <html>404')))
ck('waits, then installs by itself',q(m('1.2.5'))[-2][0]=='2' and q(m('1.2.5'),'skip 1')[-2][0]=='3'); ck('Update now',q(m('1.2.5'),'tap 90 180')[-2][0]=='3')
ck('Not now is not asked again the same day',q(m('1.2.5'),'tap 230 180','skip 60',m('1.2.5'))[-3][0]=='0'); ck('asked again next day',q(m('1.2.5'),'tap 230 180','skip 1500',m('1.2.5'))[-3][0]=='1'); ck('newer version still offered',q(m('1.2.5'),'tap 230 180',m('1.3.0'))[-3][0]=='1')
ck('rolled-back version not retried',q('tried 1.2.5',m('1.2.5'))[-3][0]=='0')
print('FAILED:',bad); sys.exit(bad>0)
