// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The page of core/file_share: a small file manager for a phone or PC. The list, then what it asks of the console.
#include <string>

#include "core/file_share.hpp"

namespace ltnx {
namespace {

constexpr const char* kStyle = R"css(*{box-sizing:border-box;min-width:0}
body{margin:0;background:#0c0e13;color:#fff;font:16px/1.45 system-ui,sans-serif;color-scheme:dark}
main.wide{max-width:64rem;margin:0 auto;padding:1.5rem 1rem 7rem}
button,.btn{font:inherit;font-weight:600;color:#fff;background:#232733;border:0;border-radius:12px;padding:.7rem 1.1rem;min-height:44px;cursor:pointer;display:inline-flex;align-items:center;gap:.55rem;width:auto;margin:0}
button:hover,.btn:hover{background:#2f3444}.main{background:#fff;color:#14161c}.main:hover{background:#dfe3ec}.red{background:#ffb4a8;color:#14161c}.red:hover{background:#ffc9c0}
svg{width:20px;height:20px;fill:none;stroke:currentColor;stroke-width:1.8;stroke-linecap:round;stroke-linejoin:round;flex:none}
:focus-visible,.btn:focus-within{outline:3px solid #9cc4ff;outline-offset:2px}
.btn input{position:absolute;opacity:0;width:1px;height:1px;padding:0}
header{display:flex;flex-wrap:wrap;gap:.75rem;align-items:center;margin-bottom:1rem}h1{font-size:1.5rem;line-height:1.2;margin:0;flex:1 1 14rem}
header div{display:flex;flex-wrap:wrap;gap:.5rem}
#w{display:flex;flex-wrap:wrap;align-items:center;gap:.1rem;margin:0 0 .75rem;color:#7d8494}#w a{color:#b4b8c2;text-decoration:none;padding:.35rem .55rem;border-radius:8px;overflow-wrap:anywhere}#w a:hover{background:#1b1f29;color:#fff}#w a:last-child{color:#fff;font-weight:600}
.box{background:#14171f;border-radius:18px;overflow:hidden}
.row{display:grid;grid-template-columns:44px 36px minmax(0,1fr) 7rem 44px 44px;align-items:center;padding:.15rem .6rem;border-top:1px solid #20242f}
.row:hover{background:#1a1e28}.row.on{background:#20304a}.head{border:0;color:#b4b8c2;font-size:.875rem}.head:hover{background:none}
.head button{background:none;padding:.3rem 0;font-weight:500;color:inherit;font-size:inherit}
.row .pic{color:#8d94a5;display:flex}.row .dir{color:#9cc4ff}
.name{color:#fff;text-decoration:none;padding:.75rem .5rem .75rem 0;overflow-wrap:anywhere}.name small{display:none;color:#9aa0ae;font-size:.85rem;font-weight:400}.name.f{font-weight:600}
.size{color:#b4b8c2;font-size:.925rem;font-variant-numeric:tabular-nums}
.ic{background:none;padding:0;width:44px;justify-content:center;color:#b4b8c2}.ic:hover{color:#fff}
label.tick{margin:0;display:flex;width:44px;height:44px;align-items:center;justify-content:center;cursor:pointer}.tick input{appearance:none;width:20px;height:20px;margin:0;padding:0;border:2px solid #4a5060;border-radius:6px;background:none;cursor:pointer}
.tick input:checked{background:#fff url("data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 16 16'%3E%3Cpath d='M3 8.5l3.2 3L13 4.8' fill='none' stroke='%2314161c' stroke-width='2.4'/%3E%3C/svg%3E");border-color:#fff}
.empty{padding:3rem 1rem;text-align:center;color:#b4b8c2;margin:0}.hint{color:#9aa0ae;font-size:.9rem;margin:.9rem .25rem}
#m{color:#ffb4a8;margin:.5rem .25rem}#m:empty{display:none}
#bar{position:fixed;left:50%;bottom:1.25rem;transform:translateX(-50%);display:flex;align-items:center;gap:.5rem;background:#2a3040;border-radius:18px;padding:.5rem .5rem .5rem 1.1rem;box-shadow:0 12px 40px #000a;max-width:calc(100vw - 1.5rem)}#bar button{background:#3a4155}#bar button.red{background:#ffb4a8}#bar span{white-space:nowrap;margin-right:.5rem}
[hidden]{display:none!important}
.job{background:#14171f;border-radius:14px;padding:.8rem 1rem;margin:0 0 .6rem;display:grid;grid-template-columns:minmax(0,1fr) auto;gap:.15rem 1rem;overflow-wrap:anywhere}.job p{margin:0;color:#b4b8c2;font-size:.9rem;white-space:pre-line}.job .bad{color:#ffb4a8}.job .x{grid-row:1;grid-column:2;padding:.35rem .8rem;font-size:.85rem;background:#2a3040}.job:has(.x) p{grid-column:1/-1}.job progress{grid-column:1/-1}
progress{width:100%;height:6px;border:0;border-radius:3px;overflow:hidden;background:#2a3040;margin-top:.45rem;appearance:none}progress::-webkit-progress-bar{background:#2a3040}progress::-webkit-progress-value{background:#fff}progress::-moz-progress-bar{background:#fff}
dialog{background:#1b1f29;color:#fff;border:0;border-radius:20px;padding:1.5rem;width:min(26rem,calc(100vw - 2rem))}dialog::backdrop{background:#000a}dialog h2{margin:0 0 .5rem;font-size:1.2rem;overflow-wrap:anywhere}dialog p{margin:0 0 1rem;color:#b4b8c2;overflow-wrap:anywhere}
dialog input{width:100%;font:inherit;padding:.75rem .9rem;border-radius:12px;border:1px solid #4a5060;background:#0c0e13;color:#fff;margin:.25rem 0 1rem}dialog div{display:flex;justify-content:flex-end;gap:.5rem}
#menu{position:absolute;background:#2a3040;border-radius:14px;padding:.35rem;display:grid;box-shadow:0 12px 40px #000a;z-index:2}#menu button{background:none;font-weight:500}#menu button:hover{background:#3a4155}#menu .del{color:#ffb4a8}
.over::after{content:"Drop it here to put it on your Switch";position:fixed;inset:.75rem;border:3px dashed #9cc4ff;border-radius:22px;background:#0c0e13e0;display:grid;place-items:center;font-size:1.3rem;font-weight:600;z-index:3}
@media(max-width:40rem){header div{width:100%;display:grid;grid-template-columns:1fr 1fr}header button{grid-column:1/-1}header .btn,header button{justify-content:center}
.row{grid-template-columns:40px 32px minmax(0,1fr) 44px 40px;padding:.1rem .3rem}.size{display:none}.name small{display:block}#bar{flex-wrap:wrap;justify-content:center}.job p{grid-column:1/-1}}
)css";

constexpr const char* kBody = R"html(<header><h1>Files on your Switch</h1><div>
<label class="btn main"><svg viewBox="0 0 24 24"><path d="M12 16V4M7 9l5-5 5 5M5 20h14"/></svg>Send files<input id="f" type="file" multiple></label>
<label class="btn"><svg viewBox="0 0 24 24"><path d="M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2zM12 16v-5M9.5 13l2.5-2.500 2.500 2.500"/></svg>Send a folder<input id="d" type="file" webkitdirectory></label>
<button id="n"><svg viewBox="0 0 24 24"><path d="M12 5v14M5 12h14"/></svg>New folder</button></div></header>
<nav id="w" aria-label="Folder"></nav><p id="m" role="status"></p><div id="j" role="status"></div>
<div class="box" id="l"></div>
<p class="hint">What you send goes into the folder you see. On a phone, keep this page on the screen until it is done: it stops when you open another app. On a PC you can also drop files and folders on this page. A folder downloads as one zip file.</p>
<div id="bar" hidden><span id="c"></span><button id="bd"></button><button id="bx" class="red">Delete</button><button id="bn" class="ic" aria-label="Select nothing"></button></div>
<dialog id="q"><form method="dialog"><h2></h2><p></p><input id="qi" autocomplete="off" spellcheck="false" aria-label="Name"><div><button type="button" id="qn">Cancel</button><button id="qy"></button></div></form></dialog>
)html";

constexpr const char* kList = R"js(
const $=i=>document.getElementById(i),list=$('l'),svg=d=>'<svg viewBox="0 0 24 24" aria-hidden="true"><path d="'+d+'"/></svg>';
const I={dir:'M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z',doc:'M6 3h8l4 4v14H6zM14 3v4h4',app:'M7 8h10a4 4 0 0 1 4 4v1a4 4 0 0 1-7 2.600h-4A4 4 0 0 1 3 13v-1a4 4 0 0 1 4-4zM8 10.500v3M6.500 12h3M16 12h.01',pic:'M4 5h16v14H4zM4 16l5-5 4 4 3-3 4 4',get:'M12 4v12M7 11l5 5 5-5M5 20h14',more:'M12 5v.01M12 12v.01M12 19v.01',x:'M6 6l12 12M18 6L6 18'};
const join=(a,b)=>(a==='/'?'':a)+'/'+b,el=(t,c,s)=>{const e=document.createElement(t);if(c)e.className=c;if(s)e.textContent=s;return e};
const size=n=>n<1000?n+' B':n<1e6?(n/1e3).toFixed(0)+' KB':n<1e9?(n/1e6).toFixed(1)+' MB':(n/1e9).toFixed(2)+' GB';
let here='/',items=[],on=new Set(),by=0,up=1;
const say=t=>{$('m').textContent=t||''};
function dlg1(title,text,yes,value,red){return new Promise(r=>{const q=$('q');q.querySelector('h2').textContent=title;q.querySelector('p').textContent=text;$('qi').hidden=value===undefined;$('qi').value=value||'';$('qy').textContent=yes;$('qy').className=red?'red':'main';
let ok=false;$('qy').onclick=()=>{ok=true};$('qn').onclick=()=>q.close();q.onclose=()=>r(ok&&(value===undefined||$('qi').value.trim()));q.showModal();if(value===undefined)$('qn').focus();else{const d=value.lastIndexOf('.');$('qi').setSelectionRange(0,d>0?d:value.length)}})}
const kind=i=>i[1]?'dir':/\.nro$/i.test(i[0])?'app':/\.(jpe?g|png|gif|webp)$/i.test(i[0])?'pic':'doc';
function menu(b,i){const old=$('menu');if(old){old.remove();if(old.b===b)return}const m=el('div');m.id='menu';m.b=b;
for(const [t,f,c] of [['Rename',()=>rename(i)],['Delete',()=>remove([i]),'del']]){const x=el('button',c,t);x.onclick=()=>{m.remove();f()};m.append(x)}
document.body.append(m);const r=b.getBoundingClientRect();m.style.left=r.right+scrollX-m.offsetWidth+'px';m.style.top=(r.bottom+m.offsetHeight>innerHeight?r.top-m.offsetHeight:r.bottom)+scrollY+'px';m.firstChild.focus()}
addEventListener('click',e=>{const m=$('menu');if(m&&!m.contains(e.target)&&!m.b.contains(e.target))m.remove()});addEventListener('keydown',e=>{if(e.key==='Escape'&&$('menu')){const b=$('menu').b;$('menu').remove();b.focus()}});
function bar(){const n=on.size;$('bar').hidden=!n;$('c').textContent=n+' selected';const all=$('all');if(all)all.checked=n>0&&n===items.length;$('bx').hidden=![...on].every(x=>items.find(i=>i[0]===x)[3])}
const tick=(name,label,f)=>{const l=el('label','tick'),c=el('input');c.type='checkbox';c.ariaLabel=label;c.onchange=()=>f(c.checked);l.append(c);return l};
function draw(){list.replaceChildren();const w=$('w');w.replaceChildren();let at='';const step=(t,p)=>{const a=el('a','',t);a.href='#'+encodeURIComponent(p);w.append(a)};step('SD card','/');for(const n of here.split('/').filter(Boolean)){at+='/'+n;w.append('\u203a');step(n,at)}
if(!items.length)return list.append(el('p','empty','This folder is empty. Drop something here, or use Send files.')),bar();
items.sort((a,b)=>b[1]-a[1]||up*(by&&!a[1]?a[2]-b[2]:a[0].localeCompare(b[0],undefined,{numeric:true,sensitivity:'base'})));
const h=el('div','row head'),t=tick('','Select everything',v=>{on=new Set(v?items.map(i=>i[0]):[]);draw()});t.firstChild.id='all';h.append(t,el('span'));
['Name','Size'].forEach((s,k)=>{const b=el('button',k?'size':'',s+(by===k?up>0?' \u2191':' \u2193':''));b.onclick=()=>{up=by===k?-up:1;by=k;draw()};h.append(b)});list.append(h);
for(const i of items){const [name,dir,bytes,free]=i,p=join(here,name),r=el('div','row'+(on.has(name)?' on':'')),c=tick(name,'Select '+name,v=>{v?on.add(name):on.delete(name);r.classList.toggle('on',v);bar()});c.firstChild.checked=on.has(name);
const k=kind(i),pic=el('span','pic '+k);pic.innerHTML=svg(I[k]);const a=el('a','name'+(dir?' f':''),name);a.append(el('small','',dir?'Folder':size(bytes)));
if(dir){a.href='#'+encodeURIComponent(p);}else{a.href=to+'get?'+new URLSearchParams({path:p});a.download=name}
const g=el('button','ic');g.innerHTML=svg(I.get);g.ariaLabel=g.title='Download '+name+(dir?' as a zip':'');g.onclick=()=>get([i]);
const o=el('button','ic');o.innerHTML=svg(I.more);o.ariaLabel='More for '+name;o.onclick=()=>menu(o,i);if(!free)o.style.visibility='hidden';
r.append(c,pic,a,el('span','size',dir?'':size(bytes)),g,o);list.append(r)}bar()}
const picked=()=>items.filter(i=>on.has(i[0]));
$('bd').innerHTML=svg(I.get)+'Download';$('bn').innerHTML=svg(I.x);$('bn').onclick=()=>{on.clear();draw()};$('bd').onclick=()=>get(picked());$('bx').onclick=()=>remove(picked());
)js";

constexpr const char* kAsk = R"js(
const M=4194304,jobs=$('j'),q=[],gone='The Switch does not answer. Is the page with the code still open there?',wait=ms=>new Promise(r=>setTimeout(r,ms)),why=e=>e.message==='404'?'The Switch has a new address now. Scan the code on it again.':gone;let busy=false,asking=Promise.resolve();
const dlg=(...a)=>asking=asking.then(()=>dlg1(...a));
const ask=async(what,args,body,signal)=>{const r=await fetch(to+what+'?'+new URLSearchParams(args),{method:'POST',body,signal});if(!r.ok)throw new Error(r.status);return r.text()};
const open=p=>{location.hash=encodeURIComponent(p)};
async function act(what,args){let a;try{a=await ask(what,args)}catch(e){a='error '+gone}return a==='done'?'':a.slice(6)||'That did not work.'}
async function load(){let want='/';try{want=decodeURIComponent(location.hash.slice(1))||'/'}catch(e){}if(want!==here)on.clear();here=want;let d;try{d=JSON.parse(await ask('ls',{path:want}))}catch(e){return say(why(e))}
if(want!==here)return;items=d.items||[];on=new Set([...on].filter(n=>items.some(i=>i[0]===n)));if(d.error)say(d.error);draw()}
const card=(title,stop)=>{const e=el('div','job'),n=el('b','',title),t=el('p','','Waiting'),b=el('progress');b.max=1;b.value=0;e.append(n,t,b);const x=stop&&el('button','x','Cancel');if(x){x.ariaLabel='Cancel '+title;x.onclick=stop;t.before(x)}jobs.prepend(e);return {e,n,t,b,end(text,bad){b.remove();if(x)x.remove();t.textContent=text;t.className=bad?'bad':'';if(!bad)setTimeout(()=>e.remove(),15000)}}};
const save=(url,name)=>{const a=el('a');a.href=to+url;a.download=name;document.body.append(a);a.click();a.remove()};
async function get(l){say('');if(l.length===1&&!l[0][1])return save('get?'+new URLSearchParams({path:join(here,l[0][0])}),l[0][0]);
const name=(l.length===1?l[0][0]:here==='/'?'SD card':here.split('/').pop())+'.zip',c=card(name);c.t.textContent='Looking what is in it\u2026';c.b.removeAttribute('value');on.clear();draw();
let a;try{a=await ask('pack',{},l.map(i=>join(here,i[0])).join('\n'))}catch(e){a='error '+gone}
if(!a.startsWith('ok '))return c.end(a.slice(6)||'That did not work.',true);const [,id,bytes,files]=a.split(' ');save('zip?'+new URLSearchParams({id,name}),name);c.end(files+(files==='1'?' file, ':' files, ')+size(+bytes)+'. Your browser saves it now. Keep the page with the code open on your Switch.')}
async function rename(i){const v=await dlg('Rename','New name for '+i[0],'Rename',i[0]);if(!v||v===i[0])return;say(await act('ren',{path:join(here,i[0]),name:v}));load()}
async function remove(l){const one=l.length===1,at=here;if(!await dlg(one?'Delete '+l[0][0]+'?':'Delete '+l.length+' things?',(l.some(i=>i[1])?'Everything in '+(one?'this folder':'the folders')+' goes too. ':'')+'This cannot be undone.','Delete',undefined,true))return;
const bad=[];say('Deleting\u2026');for(const i of l){const a=await act('del',{path:join(at,i[0])});if(a)bad.push(l.length>1?i[0]+': '+a:a);if(a===gone)break}on.clear();say(bad.join(' '));load()}
$('n').onclick=async()=>{const v=await dlg('New folder','It is made in the folder you see.','Make it','');if(!v)return;say(await act('mkdir',{path:join(here,v)}));load()};
function add(files,dirs){if(!files.length&&!dirs.length)return;const top=(files[0]?files[0].path:dirs[0]).split('/')[0],j={files,dirs,into:here,all:null,halt:new AbortController()};
j.c=card(files.length===1&&!dirs.length?files[0].path:top+(files.length>1?', '+files.length+' files':''),()=>{j.off=true;const at=q.indexOf(j);if(at>=0){q.splice(at,1);j.c.end('Cancelled.')}else{j.t.textContent='Stopping\u2026';j.halt.abort()}});j.b=j.c.b;j.t=j.c.t;q.push(j);run()}
async function run(){if(busy)return;busy=true;while(q.length)await send(q.shift());busy=false;load()}
async function send(j){const total=j.files.reduce((s,f)=>s+f.file.size,0)||1,bad=[],made=new Set();let before=0,skipped=0,sent=0,n=0,last;
const make=async p=>{if(!p||p===j.into||p==='/'||made.has(p))return;await make(p.slice(0,p.lastIndexOf('/')));made.add(p);for(let i=0;;i++){if(j.off)throw 0;try{const a=await ask('mkdir',{path:p});if(a!=='done')bad.push(p+': '+a.slice(6));return}catch(e){if(e.message==='404'||i>5)throw e;await wait(1500)}}};
try{for(const d of j.dirs)await make(join(j.into,d));
for(const f of j.files){const p=join(j.into,f.path),id=Math.random().toString(36).slice(2);await make(p.slice(0,p.lastIndexOf('/')));last=id;
let at=0,lost=0,replace=j.all?1:0;n++;
for(;;){if(j.off)throw 0;let a;j.b.value=(before+at)/total;j.t.textContent=size(before+at)+' of '+size(total)+(j.files.length>1?', file '+n+' of '+j.files.length:'');
// Read first: a file that cannot be read is told apart from a Switch that does not answer.
let d;try{d=await f.file.slice(at,at+M).arrayBuffer()}catch(e){bad.push(f.path+': This device could not read the file.');await ask('stop',{id}).catch(()=>{});break}
try{a=await ask('put',{id,path:p,size:f.file.size,at,replace},d,j.halt.signal);lost=0}catch(e){if(j.off||e.message==='404'||++lost>8)throw e;j.t.textContent='Connection lost, trying again\u2026';await wait(1500);continue}
if(a==='done'){sent++;break}
if(a==='exists'){if(j.all===null)j.all=await dlg('Replace what is there?','"'+f.path+'" is on your SD card already.'+(j.files.length>1?' Your answer counts for all files that are there already.':''),'Replace',undefined,true);if(j.all){replace=1;continue}skipped++;break}
if(!a.startsWith('ok ')){bad.push(f.path+': '+(a.slice(6)||'That did not work.'));break}
at=+a.slice(3)}
before+=f.file.size}}catch(e){if(!j.off)bad.push(why(e))}
if(j.off){if(last)try{await ask('stop',{id:last})}catch(e){}return j.c.end('Cancelled.'+(sent?' '+sent+' of '+j.files.length+' files were sent already and stay on your SD card.':''))}
const good=!bad.length;j.c.end(good?(!j.files.length?'Only the folder came, no files. If there are files in it, use Send a folder, and check that they are on this device and not only in the cloud.':skipped?(j.files.length>skipped?'Done. ':'')+(skipped===1?'1 file was left as it was.':skipped+' files were left as they were.'):'It is on your SD card.'):bad.slice(0,5).join('\n')+(bad.length>5?'\nand '+(bad.length-5)+' more':''),!good||!j.files.length)}
const plain=l=>[...l].map(f=>({file:f,path:f.webkitRelativePath||f.name}));
const none='No files came with that folder. Is it empty, or only in the cloud and not on this device yet?';
const iphone=/iPhone|iPad/.test(navigator.userAgent)||(navigator.maxTouchPoints>1&&/Mac/.test(navigator.userAgent));
for(const i of ['f','d']){$(i).onchange=e=>{const l=plain(e.target.files);say(l.length||i==='f'?'':none);add(l,[]);e.target.value=''}}
// An iPhone opens a folder that is tapped, and copies all of it before the page hears of it. One without files counts as a cancel there.
if(iphone){$('d').onclick=()=>say('Go into the folder, then tap Open at the top right. A big folder takes a moment before it starts.');
$('d').addEventListener('cancel',()=>say('No folder was sent. If you did pick one: '+none))}
async function walk(e,at,files,dirs){if(e.isFile)return files.push({file:await new Promise((y,n)=>e.file(y,n)),path:at+e.name});
dirs.push(at+e.name);const r=e.createReader();for(;;){const some=await new Promise((y,n)=>r.readEntries(y,n));if(!some.length)return;for(const x of some)await walk(x,at+e.name+'/',files,dirs)}}
for(const e of ['dragover','drop','dragleave'])addEventListener(e,async v=>{v.preventDefault();document.body.classList.toggle('over',e==='dragover');if(e!=='drop')return;
const all=[...v.dataTransfer.items].map(i=>i.webkitGetAsEntry&&i.webkitGetAsEntry()).filter(Boolean),files=[],dirs=[];try{for(const x of all)await walk(x,'',files,dirs)}catch(x){return say('The browser could not read that.')}add(files,dirs)});
addEventListener('hashchange',()=>{say('');load();scrollTo(0,0)});addEventListener('beforeunload',e=>{if(busy)e.preventDefault()});load();
)js";

}  // namespace

std::string sharePage(const std::string& token) {
    return std::string("<style>") + kStyle + "</style>" + kBody + "<script nonce=\"" + token + "\">const to='/" + token + "/';" + kList + kAsk + "</script>";
}

}  // namespace ltnx
