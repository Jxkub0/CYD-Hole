// Generated from web.html
#pragma once
static const char WEB_HTML[] = R"HTML(<!DOCTYPE html><html lang=en><meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1"><title>CYD-Hole</title><style>
*{box-sizing:border-box}body{margin:0;background:#081018;color:#e8edef;font:15px/1.4 system-ui,sans-serif}header{background:#000408;padding:12px 20px;display:flex;gap:12px;align-items:center;flex-wrap:wrap}h1{font-size:19px;margin:0 auto 0 0}h2{font-size:16px;margin:0 0 10px}main{max-width:1100px;margin:auto;padding:16px;display:grid;gap:14px;grid-template-columns:repeat(4,1fr)}
.t{border-radius:4px;padding:12px 14px;color:#fff}.t b{display:block;font-size:30px;line-height:1.2}.p{background:#182439;border-radius:4px;padding:14px;grid-column:span 2;min-width:0}.w{grid-column:1/-1}button,select,input,textarea{font:inherit;color:#fff;background:#31456b;border:1px solid #4a639a;border-radius:4px;padding:7px 11px}button{cursor:pointer}button:hover{filter:brightness(1.15)}:focus-visible{outline:2px solid #5ac7ff}input,textarea{background:#101829;min-width:0;width:100%}.g{background:#088a52}.r{background:#c6303a}
table{width:100%;border-collapse:collapse;table-layout:fixed}td{padding:5px 6px;border-top:1px solid #31456b;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}td.n{text-align:right;width:84px}.b{color:#ff7d7b}.a{color:#42db8c}.d{color:#adc2de}form{display:flex;gap:8px;margin:0 0 8px}#c{display:flex;align-items:flex-end;gap:1px;height:120px}#c i{flex:1;display:flex;flex-direction:column;justify-content:flex-end;height:100%}#c u{background:#42db8c}#c s{background:#ff7d7b}
@media(max-width:760px){main{grid-template-columns:1fr 1fr}.p{grid-column:1/-1}}</style>
<header><h1>CYD-Hole</h1><span id=st role=status></span><button onclick="go('disable&v=300')">Off for 5 min</button><button onclick="go('disable&v=0')">Turn off</button><button class=g onclick="go('enable')">Turn on</button></header>
<main><div class=t style=background:#0875b5>Total queries<b id=q></b></div><div class=t style=background:#c6303a>Queries blocked<b id=bl></b></div><div class=t style=background:#b56d08>Percentage blocked<b id=pc></b></div><div class=t style=background:#088a52>Domains on list<b id=dl></b></div>
<div class="p w"><h2>Last 24 hours: <span class=a>allowed</span> and <span class=b>blocked</span></h2><div id=c></div></div>
<div class=p><h2>Top blocked</h2><table id=tb></table></div><div class=p><h2>Top allowed</h2><table id=ta></table></div>
<div class="p w"><h2>Query log</h2><table id=lg></table></div>
<div class=p><h2>Always allow</h2><form onsubmit="add(event,'allow')"><input placeholder=example.com aria-label="Domain to allow" required><button>Add</button></form><table id=al></table></div>
<div class=p><h2>Always block</h2><form onsubmit="add(event,'deny')"><input placeholder=example.com aria-label="Domain to block" required><button>Add</button></form><table id=de></table></div>
<div class=p><h2>Blocklists</h2><p class=d>One URL per line, up to 4. Room for about 110,000 domains in total.</p><textarea id=ls rows=4 aria-label="Blocklist URLs"></textarea><p><button onclick="go('lists',$('ls').value)">Save and update now</button> <span id=um class=d></span></p></div>
<div class=p><h2>Upstream DNS</h2><form onsubmit="event.preventDefault();go('upstream&v='+$('us').value+'&ip='+$('ui').value)"><select id=us aria-label=Provider><option>Cloudflare<option>Quad9<option>Google<option>Router<option>Custom</select><input id=ui placeholder="Custom IP, e.g. 192.168.1.2" aria-label="Custom IP"><button>Save</button></form><p class=d id=inf></p></div></main><script>
const $=i=>document.getElementById(i),f=n=>n.toLocaleString();let first=1;
function row(t,c){const r=t.insertRow();for(const [x,k,h] of c){const d=r.insertCell();d.className=k||'';if(h){const b=document.createElement('button');b.textContent=x;b.onclick=h;d.append(b)}else{d.textContent=x;d.title=x}}}
async function go(c,b){const r=await fetch('/api/do?cmd='+c,{method:'POST',headers:{'X-CYD':'1'},body:b||''});if(!r.ok)alert(await r.text());first=1;load()}
function add(e,l){e.preventDefault();const i=e.target.elements[0];go(l+'&d='+encodeURIComponent(i.value));i.value=''}
async function load(){try{const s=await(await fetch('/api/state')).json(),l=await(await fetch('/api/log')).json();
$('q').textContent=f(s.total);$('bl').textContent=f(s.blocked);$('pc').textContent=(s.total?s.blocked/s.total*100:0).toFixed(1)+'%';$('dl').textContent=f(s.domains);$('st').textContent=s.off?(s.off<0?'Blocking off':'Off for '+s.off+' s'):'Blocking on';$('st').className=s.off?'b':'a';
const m=Math.max(1,...s.b.map(x=>x[0]));$('c').innerHTML=s.b.map(x=>`<i title="${x[0]} queries, ${x[1]} blocked"><u style="height:${(x[0]-x[1])/m*100}%"></u><s style="height:${x[1]/m*100}%"></s></i>`).join('');
for(const[k,a]of[['tb',s.tb],['ta',s.ta]]){$(k).innerHTML='';a.forEach(x=>row($(k),[[x[0]],[f(x[1]),'n']]))}
$('lg').innerHTML='';l.forEach(x=>row($('lg'),[[x[0],'d'],[x[1],x[4]?'b':''],[x[2],'d'],[x[3],x[4]?'b':'a'],x[4]?['Allow','n',()=>go('allow&d='+x[1])]:['Block','n',()=>go('deny&d='+x[1])]]));
for(const[k,a,n]of[['al',s.allow,'unallow'],['de',s.deny,'undeny']]){$(k).innerHTML='';a.forEach(x=>row($(k),[[x],['Remove','n',()=>go(n+'&d='+x)]]))}
$('um').textContent=s.upd;$('inf').textContent=`${s.ip} · Wi-Fi ${s.rssi} dBm · ${s.heap} KB free · up ${s.up} h`;if(first){$('ls').value=s.lists.join('\n');$('us').selectedIndex=s.us;$('ui').value=s.cip;first=0}}catch(e){$('st').textContent='Not reachable';$('st').className='b'}}
load();setInterval(load,5000)</script></html>
)HTML";
