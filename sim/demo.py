"""Feeds the simulator made-up traffic and renders each screen to PNG."""
import re,subprocess,random,math,sys,os
from PIL import Image
os.chdir(os.path.dirname(os.path.abspath(__file__))+'/..'); out='previews'; os.makedirs(out,exist_ok=True); random.seed(4)
ok=['www.google.com','api.spotify.com','github.com','i.ytimg.com','outlook.office365.com','en.wikipedia.org','api.weather.com','cdn.discordapp.com','time.apple.com','netflix.com']
ad=['googleads.g.doubleclick.net','www.google-analytics.com','app-measurement.com','ads.facebook.com','pagead2.googlesyndication.com','metrics.icloud.com','sb.scorecardresearch.com','analytics.tiktok.com']
cl=['192.168.1.20','192.168.1.23','192.168.1.31','192.168.1.42']; c=[]
for i in range(144):
    c.append('skip 10'); n=int(6+26*max(0,math.sin((i-20)/144*2*math.pi))**1.0+random.random()*9)
    for _ in range(n):
        b=random.random()<.24; d=(ad if b else ok)[min(int(random.expovariate(.45)),7)]
        c.append(f"q {d} {random.choice([1,1,28,65])} {cl[min(int(random.expovariate(.9)),3)]} {2 if b else random.choice([0,0,1])} 1")
shots=[]
def s(n): shots.append(n); c.append(f'shot {out}/{n}.ppm')
pre=['calboot 0','ssid HomeNetwork','start']; pre2=[]
c=pre+['shot '+out+'/02-ready.ppm']+c; shots.append('02-ready')
s('01-dashboard'); c+=['tap 20 72'];s('03-query-log');c+=['tap 150 120'];s('04-domain-popup');c+=['tap 250 183','tap 20 120'];s('05-top-blocked');c+=['tap 280 45'];s('06-top-clients')
c+=['tap 20 168'];s('07-blocking-on');c+=['tap 180 160'];s('08-blocking-off');c+=['tap 180 180','tap 20 216'];s('09-settings');c+=['drag 150 200 40','drag 150 200 40'];s('10-settings-more');c+=['manifest 1.5.0|cyd-hole-1.5.0.bin|1330000|'+'a'*64+'|Example notes: this line says what changed in the new version.'];s('15-update-prompt');c+=['tap 90 180'];s('16-update-installing');c+=['fwidle']
c+=['ssid','start'];s('11-wifi-setup');c+=['tap 100 50'];s('12-keyboard-empty')
for x,y in [(50,120),(100,120),(150,120),(20,186),(180,120),(60,85),(90,85),(120,85),(150,85)]: c.append(f'tap {x} {y}')
c+=['tap 295 49'];s('12-keyboard');shots.remove('12-keyboard-empty');c+=['wifi 1','tap 280 15'];s('13-connecting');c+=['wifi 3'];s('14-wrong-password');c+=['wifi 2','ssid HomeNetwork','calboot 1','hascal','start'];s('17-calibration')
c+=['calboot 0','rot 2','start'];s('20-portrait-dashboard');c+=['tap 72 300'];s('21-portrait-log');c+=['tap 100 90'];s('22-portrait-popup');c+=['tap 200 222','tap 120 300'];s('23-portrait-top');c+=['tap 168 300'];s('24-portrait-blocking')
c+=['tap 216 300'];s('25-portrait-settings');c+=['drag 100 240 40','drag 100 240 40'];s('26-portrait-settings-more');c+=['fwidle','manifest 1.5.0|f.bin|1330000|'+'a'*64+'|Example notes: this line says what changed in the new version, and it can be quite long.'];s('27-portrait-update')
c+=['tap 180 240','ssid','start'];s('28-portrait-wifi');c+=['tap 100 50','tap 60 150','tap 100 150','tap 60 190'];s('29-portrait-keyboard')
c+=['rot 0','ssid x','fast 0','start'];s('30-60fps')
c+=['fast 1','start']+[f'skip 10\nq {random.choice(ok)} 1 192.168.1.20 {random.choice([0,1])} {random.randint(5,30)}\nq {random.choice(ad)} 1 192.168.1.20 2 {random.randint(1,9)}' for _ in range(140)]
for i in range(8): c+=[f'look {i} 0','tap 20 24']; s(f'4{i}-theme')
for i in range(5): c+=[f'look 0 {i}','tap 20 24']; s(f'5{i}-font'); c+=['tap 20 72']; s(f'6{i}-font-log'); c+=['tap 20 216','drag 150 200 100']; s(f'7{i}-font-settings'); c+=['fwidle',f'manifest 1.6.{i}|f.bin|1330000|'+'a'*64+'|Example notes: this line says what changed in the new version, and it can be quite long.']; s(f'8{i}-font-update'); c+=['tap 230 180','fwidle']
for i in range(5): c+=['rot 2',f'look {i} {i}','start']; s(f'9{i}-p-dash'); c+=['tap 216 300','drag 100 240 60']; s(f'a{i}-p-set'); c+=['tap 24 300','tap 168 300']; s(f'b{i}-p-block')
c+=['rot 0','look 0 0','start','tap 20 216','drag 150 200 40','tap 150 187']; s('31-look'); c+=['drag 150 200 40']; s('32-look-fonts'); c+=['look 2 0']; s('33-look-light'); c+=['tap 20 15','tap 20 120']; s('34-light-top'); c+=['tap 20 168']; s('35-light-blocking'); c+=['ssid','start']; s('36-light-wifi'); c+=['tap 100 50','tap 50 120']; s('37-light-keys')
r=subprocess.run(['build/sim','/opt/esp/hosts.txt'],input='\n'.join(c)+'\n',text=True,capture_output=True); print(r.returncode,r.stderr[-500:])
ims=[]
for n in shots:
    im=Image.open(f'{out}/{n}.ppm'); im.resize((im.width*3,im.height*3),Image.NEAREST).save(f'{out}/{n}.png'); ims.append((n,im.resize((im.width*2,im.height*2),Image.LANCZOS)))
for f in os.listdir(out):
    if f.endswith('.ppm'): os.remove(f'{out}/{f}')
def sheet(sel,name,cols=2):
    ims_=[i for n,i in ims if n[:2] in sel]; rows=-(-len(ims_)//cols); S=Image.new('RGB',(cols*672+32,rows*512+32),(245,197,24))
    for k,i in enumerate(ims_): S.paste(i,(32+k%cols*672,32+k//cols*512))
    S.save(f'{out}/{name}.png')
def tall(sel,name,cols=5):
    ims_=[i for n,i in ims if n[:2] in sel]; rows=-(-len(ims_)//cols); S=Image.new('RGB',(cols*512+32,rows*672+32),(245,197,24))
    for k,i in enumerate(ims_): S.paste(i,(32+k%cols*512,32+k//cols*672))
    S.save(f'{out}/{name}.png')
tall(['20','21','22','23','24','25','26','27','28','29'],'sheet-5')
sheet(['01','03','05','07'],'sheet-1'); sheet(['04','06','08','09'],'sheet-2'); sheet(['30','15','10','09'],'sheet-4'); sheet(['02','10','11','12','13','14'],'sheet-3')

sheet([f'4{i}' for i in range(8)],'sheet-6'); sheet(['31','32'],'sheet-7')
import glob
W=os.environ.get('REVIEW')
if W:
    os.makedirs(W,exist_ok=True); out=W; sheet([x+str(i) for i in range(5) for x in '5678'],'fonts',4); tall([x+str(i) for x in '9ab' for i in range(5)],'portrait'); sheet(['31','32','33','34','35','36','37'],'light',3)
for f in glob.glob('previews/*.png'):
    if re.match('[5-9ab][0-4]-',os.path.basename(f)): os.remove(f)
