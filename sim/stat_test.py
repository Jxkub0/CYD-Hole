"""Statistics must survive restarts, power cuts, damaged copies and a clock that is set late."""
import subprocess,sys
bad=0
def run(c):
    r=subprocess.run(['build/sim','/opt/esp/hosts.txt'],input='\n'.join(c)+'\n',text=True,capture_output=True); assert r.returncode==0 and not r.stderr,r.stderr[:1500]; return [x[:-2].split(' at') for x in r.stdout.split('\n') if ' log ' in x]
def ck(n,c,x=''):
    global bad; bad+=not c; print('PASS' if c else 'FAIL',n,'' if c else x)
B=lambda s:{int(a.split(':')[0]):int(a.split(':')[1]) for a in s[1].split()}
Q=['q ads.test 1 192.168.1.5 2 5','q ok.test 1 192.168.1.6 1 3']
a,b=run(Q+['stats','save','load','stats']); ck('restart keeps everything',a[0]==b[0] and sum(B(b).values())==8 and '8 5 3 log 8' in b[0] and 'top ads.test 5 cli 2' in b[0],(a,b))
a=run(Q+['load','stats'])[0]; ck('nothing saved, nothing loaded',a[0].startswith('0 0 0 log 0'),a)
a=run(Q+['save','off 125','load','stats'])[0]; k=min(B(a)); ck('two hours without power show as a gap',k in(12,13) and abs(int(a[0].split()[6])-7500)<5,a)
a=run(Q+['save','off 1500','load','stats'])[0]; ck('older than a day leaves the 24 h totals, lists stay',a[0].startswith('0 0 0 log 8') and 'top ads.test 5' in a[0],a)
a=run(Q+['save','off 125','clock 0','load','q new.test 1 192.168.1.5 2 2','stats','clock 1','stats']); ck('clock set late: new queries land at now, old ones stay old',B(a[1]).get(0)==2 and sum(B(a[1]).values())==10 and min(x for x in B(a[1]) if x) in(12,13) and int(a[1][0].split()[5]) in range(7495,7506),a)
a=run(['clock 0','load']+Q+['stats','clock 1','stats']); ck('first start, clock set late',B(a[1])=={0:8} and int(a[1][0].split()[6])<5,a)
c=[]
for i in range(40): c+=[f'q d{i}.test 1 192.168.1.5 2 1','save','load']
a=run(c+['stats'])[0]; ck('40 restarts in a row',sum(B(a).values())==40 and '40 40 0 log 40' in a[0],a)
# copies: newest is number 3 = 4th place in slot 0; damaging it must fall back to number 2
at=0x98000-0x10000+3*0x4000; c=['q a.test 1 192.168.1.5 2 1','save','q a.test 1 192.168.1.5 2 1','save','q a.test 1 192.168.1.5 2 1','save']
a=run(c+['load','stats'])[0]; ck('newest copy wins',a[0].startswith('3 3'),a); a=run(c+[f'flip {at+500}','load','stats'])[0]; ck('damaged copy: the one before it is used',a[0].startswith('2 2'),a)
a=run(c+[f'flip {at+8}','load','stats'])[0]; ck('damaged header too',a[0].startswith('2 2'),a)
a=run(['calboot 0','ssid x','start']+Q+['save','clear','save','stats','load','stats','q z.test 1 192.168.1.9 2 1','stats','save','load','stats']); ck('reset also wipes saved copies',all(x[0].startswith('0 0 0 log 0') for x in a[:2]) and all(x[0].startswith('1 1 0 log 1') for x in a[2:]),a)
print('FAILED:',bad); sys.exit(bad>0)
