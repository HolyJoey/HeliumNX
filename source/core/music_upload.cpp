// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/music_upload.hpp"

#include <utility>

#include "core/fs.hpp"
#include "core/log.hpp"
#include "core/music.hpp"

namespace ltnx {
namespace {

const std::string kPart = std::string(kMusicFolder) + "/.part";

constexpr const char* kScript = R"js(
const M=1048576,list=document.getElementById('l'),drop=document.getElementById('d'),pick=document.getElementById('f'),q=[];let busy=false;
const wait=ms=>new Promise(r=>setTimeout(r,ms));
function add(files){for(const f of files){const e=document.createElement('div'),n=document.createElement('div'),b=document.createElement('progress'),t=document.createElement('p');
e.className='file';n.textContent=f.name;b.max=1;b.value=0;t.className='muted';t.textContent='Waiting';e.append(n,b,t);list.append(e);q.push({f,b,t})}
pick.value='';run()}
async function run(){if(busy)return;busy=true;while(q.length)await send(q.shift());busy=false}
async function send({f,b,t}){const end=(s,bad)=>{b.remove();t.className=bad?'bad':'';t.textContent=s};
if(!f.size)return end('This file is empty.',true);
t.textContent='Sending\u2026';let at=0,lost=0;
for(;;){let a;try{const r=await fetch(to+'?size='+f.size+'&at='+at+'&name='+encodeURIComponent(f.name),{method:'POST',body:await f.slice(at,at+M).arrayBuffer()});
if(!r.ok)throw new Error(r.status);a=await r.text();lost=0}catch(e){if(++lost>5)return end('The Switch does not answer. Is the page with the code still open there?',true);await wait(1500);continue}
if(a==='done')return end('It is on your Switch.',false);
if(!a.startsWith('ok '))return end(a.slice(6)||'That did not work.',true);
at=+a.slice(3);b.value=at/f.size}}
pick.onchange=()=>add(pick.files);
for(const e of ['dragover','drop','dragleave'])addEventListener(e,v=>{v.preventDefault();drop.classList.toggle('over',e==='dragover');if(e==='drop')add(v.dataTransfer.files)});
addEventListener('beforeunload',e=>{if(busy)e.preventDefault()});
)js";

}  // namespace

std::string musicPage(const std::string& token) {
    return "<h1>Music for your Switch</h1><label class=\"drop\" id=\"d\"><input id=\"f\" type=\"file\" accept=\".mp3,audio/mpeg\" multiple>Tap to choose MP3 files,<br>or drop them here</label>"
           "<p class=\"muted\">As many as you like. Keep this page open until they are done; on a phone also on the screen.</p>"
           "<div id=\"l\" role=\"status\"></div><script nonce=\"" + token + "\">const to='/" + token + "/song';" + kScript + "</script>";
}

std::string songFileName(std::string_view name) {
    constexpr size_t kMost = 120;
    if (const size_t slash = name.find_last_of("/\\"); slash != std::string_view::npos) name.remove_prefix(slash + 1);
    std::string s;
    for (const char c : name) s += uint8_t(c) < 0x20 || uint8_t(c) == 0x7F || std::string_view(":*?\"<>|").find(c) != std::string_view::npos ? '_' : c;
    if (!isSongFile("x" + s)) return {};
    s.resize(s.size() - 4);
    s.erase(0, s.find_first_not_of(". "));
    if (s.size() > kMost) {
        size_t end = kMost;
        while (end && (uint8_t(s[end]) & 0xC0) == 0x80) --end;  // not halfway a letter
        s.resize(end);
    }
    s.erase(s.find_last_not_of(". ") + 1);
    return (s.empty() ? "Song" : s) + ".mp3";
}

std::string MusicUpload::part(const std::string& name, uint64_t size, uint64_t at, std::string_view data) {
    if (at == 0) {
        drop();
        last_.clear();
        name_ = name, size_ = size;
        if (songFileName(name).empty()) return last_ = "error Only MP3 files work.";
        if (!size || size > kMostSong) return last_ = size ? "error This file is too large." : "error This file is empty.";
        if (!fs::makeDirs(kMusicFolder)) return last_ = "error The SD card did not take it.";
        fs::removeFile(kPart);
        file_ = fs::openAppend(kPart);
        if (!file_) return last_ = "error The SD card did not take it.";
    }
    if (name != name_ || size != size_) return "error Another file is being sent.";
    if (!file_) return last_.empty() ? "error That did not work." : last_;  // the page did not hear how it ended
    // One that came before, or the wrong one: say where to go on.
    if (at == at_ && !data.empty() && data.size() <= size_ - at_) {
        if (std::fwrite(data.data(), 1, data.size(), file_) != data.size() || std::fflush(file_) != 0) {
            drop();
            return last_ = "error The SD card did not take it. Is it full?";
        }
        at_ += data.size();
        if (at_ == size_) return finish();
    }
    return "ok " + std::to_string(at_);
}

std::string MusicUpload::finish() {
    const bool saved = std::fclose(std::exchange(file_, nullptr)) == 0;
    at_ = 0;
    const bool music = saved && isMusic(fs::root() + kPart);
    std::string file = songFileName(name_), to = std::string(kMusicFolder) + "/" + file;
    for (int i = 2; music && fs::exists(to) && i < 100; ++i) {
        file = songFileName(name_);
        file.insert(file.size() - 4, " (" + std::to_string(i) + ")");
        to = std::string(kMusicFolder) + "/" + file;
    }
    if (!music || fs::exists(to) || !fs::renameFile(kPart, to)) {
        fs::removeFile(kPart);
        return last_ = !saved ? "error The SD card did not take it. Is it full?" : music ? "error The SD card did not take it." : "error There is no music in this file.";
    }
    LOG("music: a song from a phone, %llu KB", static_cast<unsigned long long>(size_ / 1024));
    const std::scoped_lock l(mutex_);
    new_ = file.substr(0, file.size() - 4);
    return last_ = "done";
}

void MusicUpload::drop() {
    at_ = 0;
    if (!file_) return;
    std::fclose(std::exchange(file_, nullptr));
    fs::removeFile(kPart);
}

bool MusicUpload::takeNew(std::string& name) {
    const std::scoped_lock l(mutex_);
    if (new_.empty()) return false;
    name = std::exchange(new_, {});
    return true;
}

}  // namespace ltnx
