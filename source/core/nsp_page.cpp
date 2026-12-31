// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/nsp_page.hpp"

namespace ltnx {
namespace {

constexpr const char* kScript = R"js(
const M=4194304,list=document.getElementById('l'),drop=document.getElementById('d'),pick=document.getElementById('f'),q=[];
let busy=false,id=0;
const wait=ms=>new Promise(r=>setTimeout(r,ms));
const ask=async(what,body)=>{const r=await fetch(to+what,{method:'POST',body});if(!r.ok)throw new Error(r.status);return r.text()};
function add(files){for(const f of files){const e=document.createElement('div'),n=document.createElement('div'),b=document.createElement('progress'),t=document.createElement('p');
e.className='file';n.textContent=f.name;b.max=1;b.value=0;t.className='muted';t.textContent='Waiting';e.append(n,b,t);list.append(e);q.push({f,b,t})}
pick.value='';run()}
async function run(){if(busy)return;busy=true;while(q.length)await send(q.shift());busy=false}
async function send({f,b,t}){const end=(s,bad)=>{id=0;b.remove();t.className=bad?'bad':'';t.textContent=s};
let a,at=0,lost=0;
for(;;){try{a=await ask('start?size='+f.size+'&name='+encodeURIComponent(f.name));break}catch(e){if(++lost>5)return end('The Switch does not answer. Is its installer page still open?',true);await wait(2000)}}
lost=0;
for(;;){
if(a.startsWith('done'))return end(a.slice(5)||'Installed',false);
if(!a.startsWith('ok'))return end(a.slice(6)||'That did not work.',true);
const p=a.split(' ');at=+p[1];id=+p[2];b.value=at/f.size;
t.textContent=f.size-at<=M?'Installing\u2026':Math.floor(at/f.size*100)+'% of '+(f.size/1e9).toFixed(2)+' GB';
for(;;){try{a=await ask('part?id='+id+'&at='+at,await f.slice(at,at+M).arrayBuffer());lost=0;break}catch(e){
if(++lost>15)return end('The connection was lost.',true);t.textContent='Connection lost, trying again\u2026';await wait(2000)}}}}
pick.onchange=()=>add(pick.files);
for(const e of ['dragover','drop','dragleave'])addEventListener(e,v=>{v.preventDefault();drop.classList.toggle('over',e==='dragover');if(e==='drop')add(v.dataTransfer.files)});
addEventListener('beforeunload',e=>{if(busy)e.preventDefault()});
addEventListener('pagehide',()=>{if(id)navigator.sendBeacon(to+'stop?id='+id)});
)js";

}  // namespace

std::string nspPage(const std::string& token) {
    return "<h1>Install on your Switch</h1><label class=\"drop\" id=\"d\"><input id=\"f\" type=\"file\" multiple>Drop NSP or NSZ files here,<br>or tap to choose them</label>"
           "<p class=\"muted\">Games, updates and DLC, as many as you like. They are installed one after another. Keep this page open until they are done; on a phone also on the screen.</p>"
           "<div id=\"l\" role=\"status\"></div><script nonce=\"" + token + "\">const to='/" + token + "/';" + kScript + "</script>";
}

std::string NspUpload::start(const std::string& name, uint64_t size) {
    std::string why;
    if (open_) return "error Another file is being installed.";
    if (!size) return "error The file is empty.";
    if (!inbox_.begin(name, size, why)) return "error " + why;
    open_ = true;
    ++id_;
    at_ = 0, size_ = size;
    heard_ = Clock::now();
    return "ok 0 " + std::to_string(id_);
}

std::string NspUpload::finish(bool complete) {
    std::string text;
    open_ = false;
    const bool good = inbox_.end(complete, text);
    last_ = (good ? "done " : "error ") + text;
    return last_;
}

std::string NspUpload::part(int id, uint64_t at, std::string_view data) {
    if (id != id_ || !id) return "error Another file is being installed.";
    if (!open_) return last_;  // the page did not hear how it ended
    heard_ = Clock::now();
    // One that came before, or the wrong one: say where to go on.
    if (at == at_ && !data.empty() && data.size() <= size_ - at_) {
        at_ += data.size();
        if (!inbox_.write(reinterpret_cast<const uint8_t*>(data.data()), data.size())) return finish(false);
        if (at_ == size_) return finish(true);
    }
    return "ok " + std::to_string(at_) + " " + std::to_string(id_);
}

std::string NspUpload::cancel(int id) {
    if (open_ && id == id_) finish(false);
    return "ok";
}

void NspUpload::tick() {
    if (open_ && Clock::now() - heard_ > std::chrono::seconds(kSilentSeconds)) finish(false);
}

void NspUpload::drop() {
    if (open_) finish(false);
}

}  // namespace ltnx
