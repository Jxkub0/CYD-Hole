"""End-to-end test of the real DNS + web code against a fake upstream."""
import subprocess,socket,threading,time,struct,json,base64,urllib.request,urllib.error,os,sys
import dns.message,dns.query,dns.rrset,dns.flags,dns.rcode,dns.edns
os.chdir(os.path.dirname(os.path.abspath(__file__))+'/..'); seen=[]; mode={'drop':False}
def ans(wire,tcp):
    q=dns.message.from_wire(wire); r=dns.message.make_response(q); n=q.question[0]; d=n.name.to_text().lower(); seen.append((d,q))
    if d.startswith('cloaked'): r.answer=[dns.rrset.from_text(n.name,300,'IN','CNAME','x.doubleclick.net.'),dns.rrset.from_text('x.doubleclick.net.',300,'IN','A','6.6.6.6')]
    elif d.startswith('clk2'): r.answer=[dns.rrset.from_text(n.name,300,'IN','CNAME','www.google-analytics.com.'),dns.rrset.from_text('www.google-analytics.com.',300,'IN','A','6.6.6.6')]
    elif d.startswith('nx'): r.set_rcode(3); r.authority=[dns.rrset.from_text('test.',900,'IN','SOA','a. b. 1 2 3 4 60')]
    elif d.startswith('big'):
        if tcp: r.answer=[dns.rrset.from_text(n.name,60,'IN','TXT',*['"%s%03d"'%('z'*200,i) for i in range(20)])]
        else: r.flags|=dns.flags.TC
    elif n.rdtype==1: r.answer=[dns.rrset.from_text(n.name,100,'IN','A','9.8.7.6')]
    return r.to_wire()
def udp():
    s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM); s.bind(('127.0.0.1',5300))
    while 1:
        w,a=s.recvfrom(2000)
        if not mode['drop']: s.sendto(ans(w,0),a)
def tcp():
    s=socket.socket(); s.setsockopt(1,2,1); s.bind(('127.0.0.1',5300)); s.listen()
    while 1:
        c,_=s.accept(); l=struct.unpack('!H',c.recv(2))[0]; w=ans(c.recv(l),1); c.sendall(struct.pack('!H',len(w))+w); c.close()
for f in(udp,tcp): threading.Thread(target=f,daemon=True).start()
exe=sys.argv[1] if len(sys.argv)>1 else 'build/sim'
p=subprocess.Popen([exe,'/opt/esp/hosts.txt'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=open('/tmp/sim.err','w'),text=True)
def cmd(s): p.stdin.write(s+'\n'); p.stdin.flush(); p.stdout.readline()
cmd('sleep 300'); bad=0
def ck(n,c,x=''):
    global bad; bad+=not c; print('PASS' if c else 'FAIL',n,x if not c else '')
def q(d,t='A',**k): return dns.query.udp(dns.message.make_query(d,t,**k),'127.0.0.1',port=5353,timeout=2)
def ip(r): return r.answer[-1][0].to_text() if r.answer else None
def web(u,m='GET',body=None,pw='k7m2p9xq',x=True):
    r=urllib.request.Request('http://127.0.0.1:8080'+u,method=m,data=body.encode() if body is not None else (b'' if m=='POST' else None))
    if pw: r.add_header('Authorization','Basic '+base64.b64encode(f'admin:{pw}'.encode()).decode())
    if x: r.add_header('X-CYD','1')
    try:
        with urllib.request.urlopen(r,timeout=5) as f: return f.status,f.read().decode()
    except urllib.error.HTTPError as e: return e.code,e.read().decode()
ck('forward',ip(q('example.com'))=='9.8.7.6'); n=len(seen); time.sleep(1.2); r=q('ExAmPle.com'); ck('cache hit, TTL aged, case kept',len(seen)==n and r.answer[0].ttl in(98,99) and 'ExAmPle' in r.question[0].to_text(),r)
ck('block A',ip(q('www.google-analytics.com'))=='0.0.0.0'); ck('block AAAA',ip(q('www.google-analytics.com','AAAA'))=='::'); r=q('www.google-analytics.com','HTTPS'); ck('block HTTPS = no data',not r.answer and r.rcode()==0)
ck('CNAME-cloaked tracker blocked',ip(q('clk2.shop.com'))=='0.0.0.0')
r=q('nx.test'); ck('NXDOMAIN',r.rcode()==3); n=len(seen); q('nx.test'); ck('negative cache',len(seen)==n)
r=q('big.example.com','TXT'); ck('truncated flag',bool(r.flags&dns.flags.TC)); r=dns.query.tcp(dns.message.make_query('big.example.com','TXT'),'127.0.0.1',port=5353,timeout=3); ck('TCP 4KB answer',len(r.answer[0])==20)
r=dns.query.tcp(dns.message.make_query('www.google-analytics.com','A'),'127.0.0.1',port=5353,timeout=3); ck('TCP blocked',ip(r)=='0.0.0.0')
r=q('edns.example.com',use_edns=0,payload=4096,options=[dns.edns.ECSOption('1.2.3.0',24)]); m=seen[-1][1]; ck('EDNS capped, client subnet stripped',m.payload==1232 and not m.options and ip(r)=='9.8.7.6')
ck('Firefox canary',q('use-application-dns.net').rcode()==3); ck('own name',ip(q('cyd.hole'))=='192.168.1.53')
ck('web needs login',web('/',pw=None)[0]==401 and web('/api/state',pw='nope')[0]==401); ck('web page',web('/')[0]==200); ck('CSRF header needed',web('/api/do?cmd=enable','POST',x=False)[0]==403)
ck('add block',web('/api/do?cmd=deny&d=Bad.Example','POST')[0]==200 and ip(q('a.bad.example'))=='0.0.0.0' and ip(q('notbad.example'))=='9.8.7.6')
ck('add allow',web('/api/do?cmd=allow&d=google-analytics.com','POST')[0]==200 and ip(q('www.google-analytics.com'))=='9.8.7.6'); web('/api/do?cmd=unallow&d=google-analytics.com','POST'); ck('remove allow',ip(q('www.google-analytics.com'))=='0.0.0.0')
ck('reject junk domain',web('/api/do?cmd=allow&d=%22%3Cx','POST')[0]==400); ck('reject bad upstream',web('/api/do?cmd=upstream&v=4&ip=999.1.1.1','POST')[0]==400)
web('/api/do?cmd=disable&v=1','POST'); ck('disabled',ip(q('www.google-analytics.com'))=='9.8.7.6'); time.sleep(1.2); 
r=ip(q('www.google-analytics.com')); ck('auto re-enable',r=='0.0.0.0',r)
open('/tmp/list.txt','w').write('! t\n||wild.test^\n*.star.test\n0.0.0.0 host.test # c\nplain.test\n||bad.test^$third-party\n'+''.join(f'0.0.0.0 h{i}.gen.test\n' for i in range(60000))+'0.0.0.0 last.test')
ck('list update',web('/api/do?cmd=lists','POST','https://x.y/z')[0]==200); s=json.loads(web('/api/state')[1]); ck('list count',s['domains']==60005,s['domains'])
ck('list formats',[ip(q(d))for d in('a.b.wild.test','q.star.test','host.test','plain.test','h59999.gen.test','last.test')]==['0.0.0.0']*6 and [ip(q(d))for d in('sub.host.test','bad.test','www.google-analytics.com','h60000.gen.test')]==['9.8.7.6']*4)
ck('hostile name is sanitised',ip(q(dns.name.from_text('<img/src=x>.test')))=='9.8.7.6' and '<' not in web('/api/log')[1])
s1=json.loads(web('/api/state')[1]); L=json.loads(web('/api/log')[1]); ck('stats',s1['total']>=len(L)>20 and s1['blocked']>5)
import random; random.seed(1); u=socket.socket(socket.AF_INET,socket.SOCK_DGRAM); good=dns.message.make_query('example.com','A',use_edns=0).to_wire()
for i in range(20000):
    b=bytearray(good if i%2 else os.urandom(random.randint(0,600)));
    for _ in range(random.randint(0,5)):
        if b: b[random.randrange(len(b))]=random.randrange(256)
    u.sendto(bytes(b[:random.randint(0,len(b)+1)]),('127.0.0.1',5353))
    if i%200==0: time.sleep(.003)
for _ in range(100):
    c=socket.create_connection(('127.0.0.1',8080)); c.sendall(os.urandom(200) if _%2 else b'GET / HTTP/1.1\r\n\r\n'); c.close()
time.sleep(.5); ck('survives 20k malformed packets',ip(q('after.example.com'))=='9.8.7.6'); ck('web alive',web('/api/state')[0]==200)
t=time.time(); 
for i in range(1000): q('example.com')
print('   1000 cached lookups %.2fs (PC)'%(time.time()-t))
mode['drop']=True
try: q('slow.example.com'); ck('upstream down times out',False)
except dns.exception.Timeout: ck('upstream down times out',True)
mode['drop']=False; ck('recovers',ip(q('slow2.example.com'))=='9.8.7.6'); ck('still running',p.poll() is None); p.kill(); print(open('/tmp/sim.err').read()[:1500] or 'no sanitizer reports'); print('FAILED:',bad); sys.exit(bad>0)
