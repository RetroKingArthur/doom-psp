// SPDX-License-Identifier: GPL-2.0-or-later
//
// The page ADD MODS serves (server.h): one file, nothing from elsewhere (the
// computer may reach the PSP but not the internet). Most of the work is the
// browser's: ZIPs are unpacked there, each WAD looked at before it is sent
// (made for GZDoom: said at once), and every mod gets a folder of its own,
// as the launcher wants it.
//
#pragma once

namespace engine::launcher {

inline constexpr char kUploadPage[] = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>DOOM for PSP: add mods</title>
<link rel="icon" href="data:,">
<style>
:root{color-scheme:dark;--bg:#130e0c;--panel:#1f1815;--line:#3d302a;--ink:#f1e7dc;--dim:#b5a497;--gold:#f0b840;--red:#e8593f;--ok:#8fce6a}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.5 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
main{max-width:720px;margin:0 auto;padding:28px 18px 60px}
h1{margin:0;font-size:27px;letter-spacing:.01em;color:var(--gold)}
h2{margin:32px 0 8px;font-size:17px}
p{margin:6px 0}
.dim{color:var(--dim)}
#drop{margin-top:20px;padding:34px 18px;border:2px dashed var(--line);border-radius:10px;background:var(--panel);text-align:center}
#drop.over{border-color:var(--gold);background:#2a2019}
button{font:inherit;font-weight:600;color:#1a120c;background:var(--gold);border:0;border-radius:7px;padding:9px 16px;margin:10px 4px 0;cursor:pointer}
button.quiet{color:var(--ink);background:#3a2d27}
button.small{margin:0;padding:5px 11px;font-size:14px}
button:disabled{opacity:.45;cursor:default}
button:focus-visible{outline:3px solid var(--ink);outline-offset:2px}
ul{list-style:none;margin:0;padding:0}
li{display:flex;gap:12px;align-items:center;padding:10px 2px;border-bottom:1px solid var(--line)}
li>div{flex:1;min-width:0}
.name{overflow-wrap:anywhere;font-weight:600}
.note{font-size:14px;color:var(--dim);overflow-wrap:anywhere}
.good{color:var(--ok)}.bad{color:var(--red)}
progress{width:100%;height:8px;margin-top:6px;accent-color:var(--gold)}
#gone{display:none;margin-top:18px;padding:12px 14px;border-left:4px solid var(--red);background:var(--panel)}
</style></head><body><main>
<h1>DOOM for PSP: add mods</h1>
<p class="dim">Level packs and gameplay mods go straight to your PSP. ZIP files are unpacked for you.</p>
<div id="gone" role="alert"></div>
<div id="drop">
<p><b>Drop WADs, ZIPs or folders here</b></p>
<button id="pick">Choose files</button><button id="pickdir" class="quiet">Choose a folder</button>
<input id="files" type="file" multiple hidden><input id="dir" type="file" webkitdirectory hidden>
</div>
<section aria-live="polite"><ul id="queue"></ul></section>
<h2>On your PSP</h2>
<p class="dim" id="free"></p>
<ul id="have"></ul>
<p class="dim">When you're done, press the back button on the PSP. It then looks at what is new: level packs are under MAPS in a game's INFO, gameplay mods under MODS.</p>
</main>
<script>
"use strict";
const $=id=>document.getElementById(id);
const el=(tag,cls,text)=>{const e=document.createElement(tag);if(cls)e.className=cls;if(text!==undefined)e.textContent=text;return e};
const mb=n=>n<1e6?Math.max(1,Math.round(n/1e3))+" KB":n<1e9?(n/1e6).toFixed(1)+" MB":(n/1e9).toFixed(1)+" GB";
const READS=/\.(wad|deh|bex|txt)$/i, ZDOOM=/\.(pk3|ipk3|pk7|pkz)$/i;
const base=p=>p.slice(p.lastIndexOf("/")+1), stem=n=>n.replace(/\.[^.]*$/,"");
// A name the Memory Stick takes.
const clean=(n,most)=>{
  const dot=n.lastIndexOf("."),ext=dot>0&&n.length-dot<6?n.slice(dot):"";
  const own=(ext?n.slice(0,dot):n).normalize("NFKD").replace(/[^\x20-\x7e]/g,"").replace(/[<>:"\/\\|?*]/g,"_").replace(/^[. ]+|[. ]+$/g,"").slice(0,most-ext.length).replace(/[. ]+$/,"");
  return (own||"MOD")+ext};
let free=-1, have=[], busy=false, stopped=false;
const sent=new Set(); // (names added since the page was opened)

/* --- ZIPs: the directory at the end, each file inflated by the browser --- */
async function unzip(blob){
  const tail=new DataView(await blob.slice(Math.max(0,blob.size-65557)).arrayBuffer());
  let end=tail.byteLength-22;
  while(end>=0&&tail.getUint32(end,true)!==0x06054b50)end--;
  if(end<0)throw Error("not a ZIP this page can read");
  const count=tail.getUint16(end+10,true),size=tail.getUint32(end+12,true),at=tail.getUint32(end+16,true);
  const dir=new DataView(await blob.slice(at,at+size).arrayBuffer());
  const files=[];
  for(let i=0,p=0;i<count&&p+46<=dir.byteLength&&dir.getUint32(p,true)===0x02014b50;i++){
    const flags=dir.getUint16(p+8,true),method=dir.getUint16(p+10,true),packed=dir.getUint32(p+20,true),full=dir.getUint32(p+24,true);
    const n=dir.getUint16(p+28,true),x=dir.getUint16(p+30,true),c=dir.getUint16(p+32,true),head=dir.getUint32(p+42,true);
    const name=new TextDecoder(flags&0x800?"utf-8":"latin1").decode(new Uint8Array(dir.buffer,dir.byteOffset+p+46,n));
    p+=46+n+x+c;
    if(name.endsWith("/")||name.startsWith("__MACOSX/")||base(name).startsWith("."))continue;
    files.push({path:name,size:full,open:async()=>{
      if(flags&1)throw Error("the ZIP has a password");
      const h=new DataView(await blob.slice(head,head+30).arrayBuffer());
      const from=head+30+h.getUint16(26,true)+h.getUint16(28,true),body=blob.slice(from,from+packed);
      if(method===0)return body;
      if(method!==8)throw Error("the ZIP is packed in a way this page can't open");
      if(!window.DecompressionStream)throw Error("this browser can't open ZIPs: unpack it first, then drop the folder");
      const out=await new Response(body.stream().pipeThrough(new DecompressionStream("deflate-raw"))).blob();
      if(out.size!==full)throw Error("the ZIP is damaged");
      return out}});
  }
  return files}

/* --- what a WAD is --- */
async function look(blob){
  const none={wad:false};
  if(blob.size<12)return none;
  const h=new DataView(await blob.slice(0,12).arrayBuffer());
  const magic=String.fromCharCode(h.getUint8(0),h.getUint8(1),h.getUint8(2),h.getUint8(3));
  if(magic!=="IWAD"&&magic!=="PWAD")return none;
  const n=h.getUint32(4,true),at=h.getUint32(8,true);
  if(n>65536||at+n*16>blob.size)return none;
  const d=new Uint8Array(await blob.slice(at,at+n*16).arrayBuffer());
  const w={wad:true,iwad:magic==="IWAD",maps:0,zdoom:false};
  for(let i=0;i<n;i++){
    let s="";for(let c=8;c<16&&d[i*16+c];c++)s+=String.fromCharCode(d[i*16+c]);
    s=s.toUpperCase();
    if(/^(MAP\d\d|E\dM\d)$/.test(s))w.maps++;
    else if(s==="BEHAVIOR"||s==="TEXTMAP"||s==="ZSCRIPT")w.zdoom=true;
  }
  return w}

// A patch without a WAD, as a WAD: the launcher lists those (its lump
// DEHACKED: the game reads it as it reads the file).
function patchWad(blob){
  const h=new DataView(new ArrayBuffer(12)),d=new DataView(new ArrayBuffer(16));
  "PWAD".split("").forEach((c,i)=>h.setUint8(i,c.charCodeAt(0)));
  h.setUint32(4,1,true);h.setUint32(8,12+blob.size,true);
  d.setUint32(0,12,true);d.setUint32(4,blob.size,true);
  "DEHACKED".split("").forEach((c,i)=>d.setUint8(8+i,c.charCodeAt(0)));
  return new Blob([h,blob,d])}

/* --- what was dropped, as mods: a folder each --- */
async function walk(entry,path,out){
  if(entry.isFile)out.push({path:path+entry.name,file:await new Promise((y,n)=>entry.file(y,n))});
  else{const r=entry.createReader();
    for(;;){const some=await new Promise((y,n)=>r.readEntries(y,n));if(!some.length)break;
      for(const e of some)await walk(e,path+entry.name+"/",out)}}}
async function group(files){
  const mods=[],loose=[];
  const folders=new Map();
  for(const f of files){
    const name=base(f.path);
    if(name.startsWith("."))continue;
    if(/\.zip$/i.test(name)){
      const m={name:clean(stem(name),40),files:[]};
      mods.push(m);
      try{m.files=await unzip(f.file)}catch(e){m.error=e.message}
      continue}
    const one={path:f.path,size:f.file.size,open:async()=>f.file};
    const slash=f.path.indexOf("/");
    if(slash<0){loose.push(one);continue}
    const top=f.path.slice(0,slash);
    if(!folders.has(top)){const m={name:clean(top,40),files:[]};folders.set(top,m);mods.push(m)}
    folders.get(top).files.push(one)}
  // Files on their own: each WAD a mod, its patch and text with it.
  const wads=loose.filter(f=>/\.wad$/i.test(f.path));
  const own=wads.map(f=>({name:clean(stem(f.path),40),files:[f],alone:true}));
  for(const f of loose){
    if(wads.includes(f))continue;
    const m=own.find(o=>o.name.toLowerCase()===clean(stem(f.path),40).toLowerCase())||(own.length===1?own[0]:null);
    if(m)m.files.push(f);else own.push({name:clean(stem(f.path),40),files:[f]})}
  return mods.concat(own)}

// What of a mod is sent, and where to; or why none of it is.
async function plan(m){
  if(m.error)return;
  const reads=m.files.filter(f=>READS.test(f.path));
  const wads=reads.filter(f=>/\.wad$/i.test(f.path)),patches=reads.filter(f=>/\.(deh|bex)$/i.test(f.path));
  if(!wads.length&&!patches.length){
    m.error=m.files.some(f=>ZDOOM.test(f.path))?"made for GZDoom (a .pk3): it can't run on the PSP":"no WAD in it";return}
  let maps=0,zdoom=0,iwads=0;
  m.send=[];
  const used=new Set();
  for(const f of reads){
    let blob;try{blob=await f.open()}catch(e){m.error=e.message;return}
    if(/\.wad$/i.test(f.path)){
      const w=await look(blob);
      if(!w.wad)continue;
      maps+=w.maps;if(w.zdoom)zdoom++;if(w.iwad)iwads++;
      f.iwad=w.iwad}
    let name=clean(base(f.path),60);
    if(!wads.length&&patches.includes(f)){blob=patchWad(blob);name=clean(stem(base(f.path)),56)+".wad"}
    for(let n=2;used.has(name.toLowerCase());n++)name=stem(name).slice(0,52)+"_"+n+name.slice(name.lastIndexOf("."));
    used.add(name.toLowerCase());
    m.send.push({name,blob})}
  const sent=m.send.filter(f=>/\.wad$/i.test(f.name)).length;
  if(wads.length&&!sent&&!patches.length){m.error="its WAD isn't one DOOM can read";return}
  if(zdoom&&zdoom===sent){m.error="made for GZDoom: it can't run on the PSP";return}
  // (A game's own WAD goes beside the others, not in a folder.)
  m.folder=m.alone&&iwads?"":m.name+"/";
  m.what=iwads?"a game":maps?maps+(maps===1?" map":" maps"):"a gameplay mod";
  m.size=m.send.reduce((a,f)=>a+f.blob.size,0)}

/* --- sending --- */
const ask=(method,url,body,moved)=>new Promise((yes,no)=>{
  const x=new XMLHttpRequest();
  x.open(method,url);
  if(method==="POST")x.setRequestHeader("X-Doom","1");
  if(moved)x.upload.onprogress=e=>moved(e.loaded);
  x.onload=()=>x.status===200?yes(x.responseText):no(Object.assign(Error(x.responseText||"the PSP said no"),{said:true}));
  x.onerror=()=>no(Error("the connection to the PSP was lost"));
  x.send(body)});
const sentence=s=>s===s.toUpperCase()?s.charAt(0)+s.slice(1).toLowerCase():s;
async function add(files){
  if(busy||stopped||!files.length)return;
  busy=true;buttons();
  const rows=[];
  for(const m of await group(files)){
    const li=el("li"),d=el("div"),name=el("div","name",m.name),note=el("div","note","Looking at it…");
    d.append(name,note);li.append(d);$("queue").prepend(li);rows.push({m,d,note})}
  for(const {m,d,note} of rows){
    await plan(m);
    const fail=t=>{note.className="note bad";note.textContent="Not added: "+sentence(t)+"."};
    if(m.error){fail(m.error);continue}
    if(free>=0&&m.size+4194304>free){fail("it needs "+mb(m.size)+", and the Memory Stick has "+mb(free)+" free");continue}
    if(have.some(h=>h.name.toLowerCase()===(m.folder?m.name:m.send[0].name).toLowerCase())&&!confirm(m.name+" is already on your PSP. Replace its files?")){note.textContent="Left as it was.";continue}
    const bar=el("progress");bar.max=m.size||1;bar.value=0;bar.setAttribute("aria-label","Sending "+m.name);d.append(bar);
    let done=0;
    try{
      for(const f of m.send){
        const url="/api/put?path="+encodeURIComponent(m.folder+f.name);
        const moved=n=>{bar.value=done+n;note.textContent="Sending "+f.name+": "+mb(done+n)+" of "+mb(m.size)};
        moved(0);
        try{await ask("POST",url,f.blob,moved)}catch(e){if(e.said)throw e;await new Promise(y=>setTimeout(y,1500));await ask("POST",url,f.blob,moved)}
        done+=f.blob.size}
      sent.add((m.folder?m.name:m.send[0].name).toLowerCase());
      note.className="note good";note.textContent="Added: "+m.what+", "+mb(m.size)+"."}
    catch(e){fail(e.message)}
    bar.remove();
    await list()}
  busy=false;buttons();list()}

/* --- what is there --- */
const KIND={game:"Game",maps:"Level pack",mod:"Gameplay mod",addon:"Add-on"};
async function list(){
  let r;
  try{r=JSON.parse(await ask("GET","/api/list"));gone("")}
  catch(e){if(!busy)gone("Your PSP doesn't answer. Open OPTIONS, ADD MODS there again, then reload this page.");return}
  free=r.free;have=r.items;
  $("free").textContent=free>=0?mb(free)+" free on the Memory Stick":"";
  const ul=$("have");ul.textContent="";
  if(!have.length)ul.append(el("li","dim","Nothing yet."));
  for(const h of have.sort((a,b)=>a.name.localeCompare(b.name))){
    const li=el("li"),d=el("div");
    d.append(el("div","name",h.title||h.name));
    d.append(el("div","note",(sent.has(h.name.toLowerCase())?"Just added":KIND[h.kind]||"Not used by the game")+" · "+(h.title?h.name+" · ":"")+mb(h.size)));
    li.append(d);
    if(!h.keep){
      const b=el("button","quiet small","Delete");
      b.setAttribute("aria-label","Delete "+(h.title||h.name));b.disabled=busy;
      b.onclick=async()=>{
        if(!confirm("Delete "+(h.title||h.name)+" ("+mb(h.size)+") from your PSP?"))return;
        b.disabled=true;
        try{await ask("POST","/api/delete?path="+encodeURIComponent(h.name))}catch(e){alert(sentence(e.message))}
        list()};
      li.append(b)}
    ul.append(li)}}
function gone(text){stopped=!!text;$("gone").textContent=text;$("gone").style.display=text?"block":"none";buttons()}
function buttons(){for(const b of document.querySelectorAll("button"))b.disabled=busy||stopped}

$("pick").onclick=()=>$("files").click();
$("pickdir").onclick=()=>$("dir").click();
$("files").onchange=e=>{add([...e.target.files].map(f=>({path:f.name,file:f})));e.target.value=""};
$("dir").onchange=e=>{add([...e.target.files].map(f=>({path:f.webkitRelativePath||f.name,file:f})));e.target.value=""};
if(!("webkitdirectory" in $("dir"))||matchMedia("(pointer:coarse)").matches)$("pickdir").hidden=true;
for(const t of ["dragover","drop"])addEventListener(t,e=>e.preventDefault());
addEventListener("dragover",()=>$("drop").classList.add("over"));
addEventListener("dragleave",e=>{if(!e.relatedTarget)$("drop").classList.remove("over")});
addEventListener("drop",async e=>{
  $("drop").classList.remove("over");
  const entries=[...e.dataTransfer.items].map(i=>i.webkitGetAsEntry&&i.webkitGetAsEntry()).filter(Boolean),out=[];
  const plain=[...e.dataTransfer.files].map(f=>({path:f.name,file:f}));
  for(const x of entries)await walk(x,"",out);
  add(entries.length?out:plain)});
addEventListener("beforeunload",e=>{if(busy)e.preventDefault()});
setInterval(()=>{if(!busy&&!document.hidden)list()},10000);
list();
</script></body></html>
)HTML";

} // namespace engine::launcher
