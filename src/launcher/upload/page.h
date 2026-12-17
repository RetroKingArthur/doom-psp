// SPDX-License-Identifier: GPL-2.0-or-later
//
// The page ADD MODS serves (server.h): the WADS folder as a file manager,
// with the letters, skull and face of the player's own game (out of its WAD,
// art.h; without them the page is plain). One file, nothing from elsewhere
// (the computer may reach the PSP but not the internet).
//
// Most of the work is the browser's: ZIPs are unpacked there, each WAD looked
// at before it is sent (made for GZDoom: said at once), and every mod gets a
// folder of its own, as the launcher wants it.
//
#pragma once

namespace engine::launcher {

// (In pieces: a compiler need not take a longer one.)
inline constexpr char kUploadPage[] = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>DOOM for PSP: mods</title>
<link rel="icon" href="data:,">
<style>
:root{color-scheme:dark;--red:#ff4a36;--gold:#ffd23f;--grey:#a8a19a;--white:#f3eee7;--bg:#100f0e;--panel:#191716;--bar:#211e1c;--line:#35302d;--pick:#4a1812;--accent:#ff4a36;--send:#a3200f;--sendup:#c22a16;--row:#24201e;--up:#322d2a;--uphi:#403935;--edge:#57504b;--dent:#151312}
*{box-sizing:border-box}
html,body{height:100%;margin:0}
body{background:var(--bg);color:var(--grey);font:14px/1.4 ui-monospace,Menlo,Consolas,monospace;overflow:hidden}
img,canvas{image-rendering:pixelated}
#win{position:relative;display:grid;grid-template:auto auto 1fr auto/240px 1fr;width:min(1120px,calc(100vw - 48px));height:calc(100vh - 48px);margin:24px auto;background:var(--panel);border:2px solid var(--line)}
#win>*{min-width:0}
header{grid-column:1/-1;display:flex;flex-wrap:wrap;align-items:center;gap:6px 8px;padding:10px 14px;background:var(--bar);border-bottom:2px solid var(--line)}
button{position:relative;display:inline-flex;align-items:center;gap:8px;min-height:36px;padding:6px 12px;font:inherit;font-weight:700;color:var(--white);background:var(--up);border:2px solid;border-color:var(--edge) var(--dent) var(--dent) var(--edge);cursor:pointer}
button:hover:not(:disabled){background:var(--uphi)}
button:active:not(:disabled){border-color:var(--dent) var(--edge) var(--edge) var(--dent)}
button:disabled{opacity:.35;cursor:default}
button:focus-visible,#rows:focus-visible,input:focus-visible{outline:2px solid var(--accent);outline-offset:2px}
#send{margin-left:auto;background:var(--send)}
#send:hover:not(:disabled){background:var(--sendup)}
#crumbs{grid-column:2;display:flex;flex-wrap:wrap;gap:4px 8px;align-items:center;padding:10px 14px;border-bottom:1px solid var(--line)}
#crumbs button,#tree button{min-height:0;background:none;border:0}
#crumbs button{padding:3px 4px}
#tree{grid-row:2/4;grid-column:1;border-right:2px solid var(--line);padding:8px;overflow:auto}
#tree button{display:flex;gap:8px;width:100%;padding:6px;text-align:left;font-weight:400;color:var(--grey)}
#tree button span{overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
#tree button svg{flex:none;width:18px;height:18px}
#tree button:hover{color:var(--white)}
#tree button.on{background:var(--up);color:var(--white);font-weight:700}
#list{grid-column:2;overflow:auto;padding:0}
#rows{list-style:none;margin:0;padding:0;min-height:100%}
#rows li{display:grid;grid-template-columns:20px 36px 1fr auto;align-items:center;gap:10px;min-height:50px;padding:5px 14px 5px 10px;border-bottom:1px solid var(--row);cursor:default;user-select:none;-webkit-user-select:none}
#rows li:hover{background:var(--bar)}
#rows li.sel{background:var(--pick)}
#rows li>div{min-width:0;overflow:hidden}
#rows .icon svg{display:block;width:32px;height:32px}
#rows .skull{position:relative;height:32px;visibility:hidden}
#rows .skull img{position:absolute;left:0;top:50%;transform:translateY(-50%);width:20px}
#rows li.cur .skull{visibility:visible}
.over{box-shadow:inset 0 0 0 2px var(--accent)}
.sub,.size{font-size:13px;color:var(--grey);overflow-wrap:anywhere}
#rows .sub{margin-top:3px}
#rows li.sel .sub,#rows li.sel .size{color:#e2d8ce}
.sub.gold{color:var(--gold)}.sub.red{color:var(--red)}
#rows .drop{display:block;margin:14px;padding:18px 12px;min-height:0;border:2px dashed var(--edge);text-align:center;color:var(--grey)}
#rows .drop:hover{background:none}
#jobs{list-style:none;margin:0;padding:0;max-height:27vh;overflow:auto;background:var(--bar)}
#jobs li{display:flex;gap:12px;align-items:center;padding:9px 14px;border-top:1px solid var(--line)}
#jobs li>div{flex:1;min-width:0}
.bar{height:8px;margin-top:6px;background:var(--up)}
.bar i{display:block;height:100%;width:0;background:var(--accent)}
#foot{grid-column:1/-1}
#say{padding:9px 14px;min-height:38px;border-top:2px solid var(--line);background:var(--bar)}
#hud{display:grid;grid-template-columns:1fr 1fr 96px 1fr 1fr;align-items:center;border-top:2px solid var(--line);min-height:76px;text-align:center;background:var(--bg)}
#hud>div{padding:6px 8px;border-left:1px solid var(--line);min-height:74px;display:flex;flex-direction:column;justify-content:center;align-items:center;gap:6px}
#hud>div:first-child{border-left:0}
#hud .big{display:flex;align-items:center;height:30px;font-size:26px;font-weight:700;color:var(--accent)}
#hud .label{font-size:13px}
.px{display:inline-block;vertical-align:middle;font-weight:700}
.px canvas{display:block}
.vh{position:absolute;width:1px;height:1px;overflow:hidden;clip-path:inset(50%);white-space:nowrap}
.red{color:var(--red)}.gold{color:var(--gold)}.own{color:var(--accent)}.white{color:var(--white)}.grey{color:var(--grey)}
dialog{width:min(520px,calc(100vw - 32px));padding:22px;color:var(--grey);background:var(--panel);border:2px solid var(--edge);text-align:center}
dialog::backdrop{background:rgba(0,0,0,.7)}
dialog p{margin:0 0 12px}
dialog .choice{display:flex;justify-content:center;gap:10px;margin-top:16px}
input[type=text]{width:100%;padding:10px;font:inherit;font-size:16px;color:var(--white);background:var(--bg);border:2px solid var(--edge)}
#drophint{display:none;position:absolute;inset:8px;z-index:2;align-items:center;justify-content:center;background:rgba(0,0,0,.85);border:4px dashed var(--accent);pointer-events:none}
.dropping #drophint{display:flex}
@media(max-width:760px){
 #win{width:100vw;height:100dvh;margin:0;border:0;grid-template-columns:1fr}
 #tree{display:none}#crumbs,#list{grid-column:1}
 header{padding:8px}button{padding:6px 9px}
 #rows .px,#say .px{max-width:100%}#rows .px canvas,#say .px canvas{max-width:100%;height:auto!important}
 #rows li{grid-template-columns:36px 1fr auto;padding-left:14px}#rows .skull{display:none}
 #hud{min-height:62px;grid-template-columns:1fr 80px 1fr}#hud>div{padding:4px;min-height:62px}#hud .opt{display:none}
}
@media(prefers-reduced-motion:no-preference){#rows .skull img:last-child{animation:b .5s steps(1) infinite}@keyframes b{50%{opacity:0}}}
</style></head><body>
<h1 class="vh">DOOM for PSP: your WADS folder</h1>
<div id="win"><div id="drophint"></div>
<header>
<button id="up" title="Up one folder">Up</button><button id="new">New folder</button>
<button id="get">Download</button><button id="ren">Rename</button><button id="del">Delete</button>
<button id="send">Upload</button>
<input id="files" type="file" multiple hidden></header>
<nav id="tree" aria-label="Folders"></nav>
<nav id="crumbs" aria-label="Where you are"></nav>
<div id="list"><ul id="rows" role="listbox" aria-multiselectable="true" aria-label="Files" tabindex="0"></ul></div>
<div id="foot"><ul id="jobs"></ul><div id="say" role="status" aria-live="polite"></div>
<div id="hud"><div><span class="big" id="hmods"></span><span id="lmods" class="label"></span></div>
<div class="opt"><span class="big" id="hmaps"></span><span id="lmaps" class="label"></span></div>
<div><img id="face" alt="" height="62" hidden></div>
<div class="opt"><span class="big" id="hgames"></span><span id="lgames" class="label"></span></div>
<div><span class="big" id="hfree"></span><span id="lfree" class="label"></span></div></div></div>
</div>
<dialog id="ask"></dialog>
)HTML"
                                      R"HTML(<script>
"use strict";
const $=id=>document.getElementById(id);
const el=(tag,cls,text)=>{const e=document.createElement(tag);if(cls)e.className=cls;if(text!==undefined)e.textContent=text;return e};
const mb=n=>n<1e6?Math.max(1,Math.round(n/1e3))+" KB":n<1e9?(n/1e6).toFixed(1)+" MB":(n/1e9).toFixed(1)+" GB";
const READS=/\.(wad|deh|bex|txt)$/i, ZDOOM=/\.(pk3|ipk3|pk7|pkz)$/i, PLAYS=/\.(wad|deh|bex)$/i, SOUNDS=/\.(sf2|op2)$/i;
const base=p=>p.slice(p.lastIndexOf("/")+1), stem=n=>n.replace(/\.[^.]*$/,""), up=p=>p.includes("/")?p.slice(0,p.lastIndexOf("/")):"";
const same=(a,b)=>a.toLowerCase()===b.toLowerCase(), join=(a,b)=>a?a+"/"+b:b;
// A name the Memory Stick takes.
const clean=(n,most)=>{
  const dot=n.lastIndexOf("."),ext=dot>0&&n.length-dot<6?n.slice(dot):"";
  const own=(ext?n.slice(0,dot):n).normalize("NFKD").replace(/[^\x20-\x7e]/g,"").replace(/[<>:"\/\\|?*]/g,"_").replace(/^[. ]+|[. ]+$/g,"").slice(0,most-ext.length).replace(/[. ]+$/,"");
  return (own||"MOD")+ext};

/* --- the game's graphics --- */
let art={pics:{}}, font=null;
const pic=name=>art.pics[name]?"data:image/png;base64,"+art.pics[name]:"";
const load=src=>new Promise(y=>{const i=new Image();i.onload=()=>y(i);i.onerror=()=>y(null);i.src=src});
// The page in the letters' own colour: the buttons, the row chosen, and the
// dark behind all of it a little. (Grey letters: a grey page.)
function theme(d){
  let x=0,y=0,vivid=0,all=0;
  for(let i=0;i<d.length;i+=4){if(d[i+3]<128)continue;
    const [h,s,l]=hsl(d[i],d[i+1],d[i+2]),w=s*Math.min(l,1-l)*2;x+=Math.cos(h*Math.PI/180)*w;y+=Math.sin(h*Math.PI/180)*w;vivid+=w;all++}
  if(!all)return;
  const hue=(Math.atan2(y,x)*180/Math.PI+360)%360,sat=Math.min(1,vivid/all*2.2)<.12?0:Math.min(88,30+vivid/all*130);
  const c=(s,l)=>`hsl(${hue.toFixed()} ${(sat*s).toFixed()}% ${l}%)`;
  // (As light as white letters on it allow.)
  let up=44;while(up>14&&light(hue,sat*.9,up)>.16)up--;
  for(const [name,v] of Object.entries({accent:c(1,64),send:c(.9,up),sendup:c(.9,up+5),pick:c(.6,17),bg:c(.16,5.5),panel:c(.14,9),bar:c(.14,12),row:c(.14,13),line:c(.14,20),up:c(.14,18),uphi:c(.16,24),edge:c(.12,33),dent:c(.14,7)}))document.documentElement.style.setProperty("--"+name,v);
  return rgb(hue,sat,64)}
const rgb=(h,s,l)=>{s/=100;l/=100;return[0,8,4].map(n=>{const k=(n+h/30)%12;return 255*(l-s*Math.min(l,1-l)*Math.max(-1,Math.min(k-3,9-k,1)))})};
function hsl(r,g,b){r/=255;g/=255;b/=255;const a=Math.max(r,g,b),z=Math.min(r,g,b),l=(a+z)/2,d=a-z;
  if(!d)return[0,0,l];
  return[60*(a===r?((g-b)/d+6)%6:a===g?(b-r)/d+2:(r-g)/d+4),d/(1-Math.abs(2*l-1)),l]}
function light(h,s,l){s/=100;l/=100;const f=n=>{const k=(n+h/30)%12,v=l-s*Math.min(l,1-l)*Math.max(-1,Math.min(k-3,9-k,1));return v<=.04045?v/12.92:((v+.055)/1.055)**2.4};
  return .2126*f(0)+.7152*f(8)+.0722*f(4)}
async function dress(){
  try{art=JSON.parse(await call("GET","/api/art"));art.pics=art.pics||{}}catch(e){return}
  if(art.font){
    // The letters in the launcher's colours: each pixel's brightness in the hue.
    const red=await load("data:image/png;base64,"+art.font.png);
    if(red){font={...art.font,ink:{red}};
      const c=el("canvas");c.width=red.width;c.height=red.height;const g=c.getContext("2d");g.drawImage(red,0,0);
      const all=g.getImageData(0,0,c.width,c.height).data,own=theme(all)||[255,90,70];
      // (Some fonts are dark: all as light as the lightest.)
      let most=1;for(let i=0;i<all.length;i+=4)if(all[i+3]>127)most=Math.max(most,all[i],all[i+1],all[i+2]);
      for(const [name,rgb] of [["own",own],["red",[255,90,70]],["gold",[255,210,63]],["white",[255,255,255]],["grey",[178,171,164]]]){
        const c=el("canvas");c.width=red.width;c.height=red.height;const g=c.getContext("2d");g.drawImage(red,0,0);
        const d=g.getImageData(0,0,c.width,c.height);
        for(let i=0;i<d.data.length;i+=4){const l=Math.min(1,Math.max(d.data[i],d.data[i+1],d.data[i+2])/most);for(let k=0;k<3;k++)d.data[i+k]=rgb[k]*l}
        g.putImageData(d,0,0);font.ink[name]=c}}}
  look_()}
// The face, as in the game: how he is tells how much room the stick has (hurt
// as it fills), and he looks about; for a moment, what just happened.
let mood=0,health=0;
const words=t=>t===t.toUpperCase()?t.toLowerCase().replace(/(^|[ -])[a-z]/g,c=>c.toUpperCase()):t;
const HURT=[["Plenty of room on the Memory Stick",2e9],["Getting full",1e9],["Filling up",5e8],["Nearly full",2e8],["Almost no room left",0]];
function show(name,why){const src=pic(name)||pic("st01");if(!src)return;const f=$("face");if(f.src!==src)f.src=src;f.hidden=false;f.title=f.alt=why}
function look_(){if(mood||stopped)return;show("st"+health+[1,1,1,0,2][Math.floor(Math.random()*5)],HURT[health][0])}
function face(name,why,ms){clearTimeout(mood);mood=0;show(name,why);if(ms)mood=setTimeout(()=>{mood=0;look_()},ms)}
setInterval(()=>look_(),1500);
/* --- the icons: folders and files, in pixels --- */
const draw_=(...parts)=>'<svg viewBox="0 0 16 16" shape-rendering="crispEdges" aria-hidden="true">'+parts.map(([c,d])=>`<path fill="${c}" d="${d}"/>`).join("")+"</svg>";
const folder=(back,front,edge,...mark)=>draw_([back,"M1 2h5v1h1v1h8v10H1z"],[front,"M1 6h14v8H1z"],[edge,"M1 6h14v1H1z"],...mark);
const sheet=(...mark)=>draw_(["#d8d0c4","M3 1h7v1h1v1h1v1h1v11H3z"],["#8f877c","M10 1v3h3V4h-1V3h-1V2h-1z"],...mark);
const ICONS={
  folder:folder("#a97a1c","#e0a92e","#f7cf62"),
  // (A level pack: two rooms and a door on it; a gameplay mod: a sight.)
  maps:folder("#2d5687","#4483c4","#7fb4ea",["#fff","M3 8h10v5H3z"],["#4483c4","M4 9h3v3H4zM8 9h4v3H8zM7 10h1v1H7z"]),
  mod:folder("#7d2118","#c03a2a","#ea6b59",["#fff","M7 8h2v1H7zM7 12h2v1H7zM5 10h2v1H5zM9 10h2v1H9z"]),
  games:folder("#57504b","#857c74","#b1a79d",["#2a2624","M6 10h4v3H6zM6 8h1v2H6zM9 8h1v2H9zM7 7h2v1H7z"]),
  game:sheet(["#b3261a","M4 6h8v7H4z"],["#fff","M6 7h4v1h1v2h-1v2H6v-2H5V8h1z"],["#b3261a","M6 9h1v1H6zM9 9h1v1H9zM7 11h2v1H7z"]),
  wad:sheet(["#4483c4","M4 6h8v7H4z"],["#fff","M5 7h6v5H5z"],["#4483c4","M6 8h1v3H6zM8 8h2v3H8zM7 9h1v1H7z"]),
  patch:sheet(["#3f9142","M7 6h2v2h2v2H9v2H7v-2H5V8h2z"]),
  file:sheet(["#8f877c","M5 6h6v1H5zM5 8h6v1H5zM5 10h6v1H5zM5 12h4v1H5z"])};
// Text in the game's font (2: a letter 16 pixels high); real text with it for
// screen readers, and alone where the game has no letter for it.
function px(text,ink,scale=2){
  const out=el("span","px "+ink);
  if(!font){out.textContent=text;return out}
  const up=String(text).toUpperCase(),w=c=>{const i=c.charCodeAt(0)-33;return i>=0&&i<64&&font.widths[i]||4};
  let wide=0;for(const c of up)wide+=w(c);
  const c=el("canvas");c.width=Math.max(1,wide)*2;c.height=font.high*2;c.style.width=wide*scale+"px";c.style.height=font.high*scale+"px";c.setAttribute("aria-hidden","true");
  const g=c.getContext("2d");g.imageSmoothingEnabled=false;let x=0;
  for(const ch of up){const i=ch.charCodeAt(0)-33;if(i>=0&&i<64&&font.widths[i])g.drawImage(font.ink[ink],i*font.cell,0,font.widths[i],font.high,x*2,0,font.widths[i]*2,font.high*2);x+=w(ch)}
  out.append(c,el("span","vh",text));return out}
function big(where,n,percent){
  const b=$(where);b.textContent="";b.setAttribute("aria-label",n+(percent?" percent":""));
  if(!pic("n0")){b.textContent=n+(percent?"%":"");return}
  for(const name of [...String(n)].map(d=>"n"+d).concat(percent?["percent"]:[])){const i=el("img");i.alt="";i.src=pic(name);i.height=32;b.append(i)}}
const put=(where,...what)=>{where.textContent="";where.append(...what)};
const sentence=s=>s===s.toUpperCase()?s.charAt(0)+s.slice(1).toLowerCase():s;
let quiet=0;
function say(text,ink="red",ms=7000){put($("say"),px(text,ink));clearTimeout(quiet);if(ms)quiet=setTimeout(()=>say(count(),"grey",0),ms)}

/* --- the folder --- */
let items=new Map(), cwd="", sel=new Set(), cur="", free=-1, busy=false, stopped=false;
const key=p=>p.toLowerCase(), item=p=>items.get(key(p));
const inside=d=>[...items.values()].filter(i=>same(up(i.p),d));
const size=i=>i.s!==undefined?i.s:[...items.values()].reduce((a,x)=>a+(key(x.p).startsWith(key(i.p)+"/")?x.s||0:0),0);
const order=(a,b)=>(a.s===undefined?0:1)-(b.s===undefined?0:1)||base(a.p).localeCompare(base(b.p),undefined,{numeric:true});
function count(){const all=inside(cwd),d=all.filter(i=>i.s===undefined).length,f=all.length-d;
  return d+(d===1?" folder, ":" folders, ")+f+(f===1?" file":" files")}
function kind(i){
  if(i.k)return{game:"Game",maps:"Level pack",mod:"Gameplay mod",addon:"Add-on"}[i.k];
  if(i.s===undefined)return i.x?"Games":i.n?"New mod":"Folder";
  const e=(i.p.match(/\.([^.\/]+)$/)||["",""])[1].toLowerCase();
  return{wad:"WAD",deh:"Patch",bex:"Patch",txt:"Text"}[e]||(e?e+" file":"File")}
function icon(i){
  if(i.s===undefined)return i.x?"games":i.k==="maps"||i.k==="addon"?"maps":i.k==="mod"?"mod":"folder";
  return i.k==="game"?"game":/\.wad$/i.test(i.p)?"wad":/\.(deh|bex)$/i.test(i.p)?"patch":"file"}
async function refresh(){
  let r;
  try{r=JSON.parse(await call("GET","/api/list"))}catch(e){if(!busy)gone(true);return}
  gone(false);free=r.free;items=new Map(r.items.map(i=>[key(i.p),i]));
  while(cwd&&!item(cwd))cwd=up(cwd);
  for(const p of [...sel])if(!item(p))sel.delete(p);
  if(cur&&!item(cur))cur="";
  draw()}
function draw(){
  // The tree.
  const tree=$("tree");tree.textContent="";
  const branch=(p,depth)=>{
    const b=el("button",same(p,cwd)?"on":"");b.style.paddingLeft=6+depth*14+"px";
    b.innerHTML=ICONS[p?icon(item(p)):"folder"];b.append(el("span","",p?item(p).t?same(item(p).t,base(p))?base(p):words(item(p).t):base(p):"WADS"));b.title=p?base(p):"WADS";b.onclick=()=>go(p);target(b,p);tree.append(b);
    if(!depth||same(p,cwd)||key(cwd+"/").startsWith(key(p)+"/"))for(const i of inside(p).filter(i=>i.s===undefined).sort(order))branch(i.p,depth+1)};
  branch("",0);
  // Where you are.
  const crumbs=$("crumbs");crumbs.textContent="";
  let at="";
  for(const part of ["",...cwd.split("/").filter(Boolean)]){at=join(at,part);const here=at,b=el("button");b.append(px(part||"WADS",same(here,cwd)?"own":"grey"));b.onclick=()=>go(here);target(b,here);if(part)crumbs.append(px("/","grey"));crumbs.append(b)}
  // What is in it.
  const rows=$("rows");rows.textContent="";
  const all=inside(cwd).sort(order);
  if(!all.length){rows.append(px("Nothing here yet.","white"));rows.firstChild.style.padding="26px 14px 6px"}
  all.forEach((i,n)=>{
    const li=el("li",(sel.has(i.p)?"sel ":"")+(same(cur,i.p)?"cur":""));
    li.id="r"+n;li.dataset.p=i.p;li.setAttribute("role","option");li.setAttribute("aria-selected",sel.has(i.p));
    const skull=el("span","skull");for(const s of ["skull1","skull2"])if(pic(s)){const m=el("img");m.alt="";m.src=pic(s);skull.append(m)}
    const ic=el("span","icon");ic.innerHTML=ICONS[icon(i)];
    const name=el("div");name.title=base(i.p);name.append(px(i.s===undefined&&i.t?i.t:base(i.p),"white"));
    name.append(el("div","sub"+(i.n?" gold":""),kind(i)+(i.t&&i.s!==undefined?": "+i.t:i.t&&!same(i.t,base(i.p))?" in "+base(i.p):"")));
    li.append(skull,ic,name,el("span","size",i.s===undefined&&!inside(i.p).length?"Empty":mb(size(i))));
    li.onclick=e=>pick(i.p,e);li.ondblclick=()=>open(i);
    if(!i.x){li.draggable=true;li.ondragstart=e=>{if(!sel.has(i.p)){sel=new Set([i.p]);cur=i.p}e.dataTransfer.setData("text/x-doom","1");e.dataTransfer.effectAllowed="move"}}
    if(i.s===undefined)target(li,i.p);
    rows.append(li)});
  const hint=el("li","drop",touch?"Press Upload to add WADs, ZIPs or SoundFonts":"Drop WADs, ZIPs, folders or SoundFonts here, or press Upload");hint.setAttribute("role","presentation");rows.append(hint);
  const on=all.findIndex(i=>same(i.p,cur));if(on>=0)rows.setAttribute("aria-activedescendant","r"+on);else rows.removeAttribute("aria-activedescendant");
  // The status bar.
  const folders=[...items.values()],kinds=k=>new Set(folders.filter(i=>i.k===k).map(i=>i.t)).size+(k==="maps"?folders.filter(i=>i.n&&i.s===undefined).length:0);
  big("hmods",kinds("mod"));big("hmaps",kinds("maps"));big("hgames",folders.filter(i=>i.k==="game").length);
  const gb=free/1e9;big("hfree",free<0?0:gb>=1?Math.floor(gb):Math.floor(free/1e6));
  $("lmods").textContent="Gameplay mods";$("lmaps").textContent="Level packs";$("lgames").textContent="Games";$("lfree").textContent=gb>=1?"GB free":"MB free";
  health=free<0?0:Math.max(0,HURT.findIndex(h=>free>=h[1]));look_();
  buttons();if(!quiet)say(count(),"grey",0)}
function buttons(){
  const s=[...sel].map(item).filter(Boolean),free=s.length&&!busy&&!stopped&&s.every(i=>!i.x);
  $("up").disabled=!cwd;$("new").disabled=$("send").disabled=busy||stopped;
  $("ren").disabled=!(free&&s.length===1);$("del").disabled=!free;$("get").disabled=!(free&&s.every(i=>i.s!==undefined))}
function go(p){cwd=p;sel.clear();cur="";draw();$("list").scrollTop=0;say(count(),"grey",0)}
const touch=matchMedia("(pointer:coarse)").matches;
function open(i){if(i.s===undefined)go(i.p)}
function pick(p,e){
  const all=inside(cwd).sort(order).map(i=>i.p);
  // (A finger: the first touch chooses, the next one opens.)
  if(touch&&sel.size===1&&sel.has(p)&&item(p).s===undefined){open(item(p));return}
  if(e.shiftKey&&cur){const a=all.indexOf(cur),b=all.indexOf(p);sel=new Set(all.slice(Math.min(a,b),Math.max(a,b)+1))}
  else if(e.metaKey||e.ctrlKey){sel.has(p)?sel.delete(p):sel.add(p);cur=p}
  else{sel=new Set([p]);cur=p}
  // (Not drawn anew: a second click must find the same row.)
  for(const li of $("rows").children){const q=li.dataset.p;if(!q)continue;const on=sel.has(q);li.className=(on?"sel ":"")+(same(q,cur)?"cur":"");li.setAttribute("aria-selected",on);
  }
  buttons();
  if(sel.size)say(sel.size===1?kind(item(p))+", "+mb(size(item([...sel][0]))):sel.size+" chosen","grey",0);else say(count(),"grey",0)}
$("rows").onkeydown=e=>{
  const all=inside(cwd).sort(order).map(i=>i.p);let n=all.indexOf(cur);
  if(e.key==="ArrowDown")n=Math.min(all.length-1,n+1);else if(e.key==="ArrowUp")n=Math.max(0,n-1);
  else if(e.key==="Home")n=0;else if(e.key==="End")n=all.length-1;
  else if(e.key==="Enter"&&cur){open(item(cur));e.preventDefault();return}
  else if(e.key==="Backspace"){if(cwd)go(up(cwd));e.preventDefault();return}
  else if(e.key==="Delete"&&!$("del").disabled){$("del").click();return}
  else if(e.key==="F2"&&!$("ren").disabled){$("ren").click();e.preventDefault();return}
  else return;
  e.preventDefault();if(all[n]){pick(all[n],{});$("rows").children[n].scrollIntoView({block:"nearest"})}};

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
    // (A SoundFont or an OPL bank: the music's, on its own.)
    if(SOUNDS.test(name)){mods.push({name:clean(stem(name),40),files:[one],alone:true});continue}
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
  // Music: a SoundFont (.sf2) or OPL instruments (.op2, a GENMIDI), checked,
  // for SOUNDFONTS/ (SETTINGS, SOUND chooses them on the PSP).
  const sounds=m.files.filter(f=>SOUNDS.test(f.path));
  if(sounds.length&&!m.files.some(f=>/\.wad$/i.test(f.path))){
    m.send=[];
    for(const f of sounds){
      let blob;try{blob=await f.open()}catch(e){m.error=e.message;return}
      const head=String.fromCharCode(...new Uint8Array(await blob.slice(0,12).arrayBuffer()));
      const sf2=/\.sf2$/i.test(f.path);
      if(sf2?!(head.startsWith("RIFF")&&head.slice(8)==="sfbk"):!head.startsWith("#OPL_II#")){
        m.error=sf2?"it isn't a SoundFont the game can read":"it isn't an OPL instrument bank (GENMIDI)";return}
      m.send.push({name:clean(base(f.path),60),blob})}
    m.sound=true;m.inFolder=false;
    m.what=sounds.some(f=>/\.sf2$/i.test(f.path))?"a SoundFont: choose it in SETTINGS, SOUND":"OPL instruments: choose them in SETTINGS, SOUND";
    m.size=m.send.reduce((a,f)=>a+f.blob.size,0);
    return}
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
  m.inFolder=!(m.alone&&iwads);
  m.what=iwads?"a game":maps?maps+(maps===1?" map":" maps"):"a gameplay mod";
  m.size=m.send.reduce((a,f)=>a+f.blob.size,0)}

/* --- asking --- */
const call=(method,url,body,moved)=>new Promise((yes,no)=>{
  const x=new XMLHttpRequest();
  x.open(method,url);
  if(method==="POST")x.setRequestHeader("X-Doom","1");
  if(moved)x.upload.onprogress=e=>moved(e.loaded);
  x.onload=()=>x.status===200?yes(x.responseText):no(Object.assign(Error(x.responseText||"the PSP said no"),{said:true}));
  x.onerror=()=>no(Error("the connection to the PSP was lost"));
  x.send(body)});
const to=(what,p,q)=>"/api/"+what+"?path="+encodeURIComponent(p)+(q===undefined?"":"&to="+encodeURIComponent(q));
// As the game asks: Y or N; or a name.
function ask(lines,yes,no,value){return new Promise(done=>{
  const d=$("ask");d.textContent="";
  for(const [text,ink] of lines)for(const part of wrap(text,Math.min(460,innerWidth-90))){const p=el("p");p.append(px(part,ink));d.append(p)}
  let input;
  if(value!==undefined){input=el("input");input.type="text";input.value=value;input.maxLength=80;input.setAttribute("aria-label",lines[0][0]);d.append(input)}
  const row=el("div","choice"),y=el("button"),n=el("button");y.append(px(yes,"white"));n.append(px(no,"grey"));row.append(y,n);d.append(row);
  const end=v=>{d.onkeydown=null;d.oncancel=null;d.close();done(v);$("rows").focus()};
  y.onclick=()=>end(input?input.value.trim():true);n.onclick=()=>end(null);d.oncancel=e=>{e.preventDefault();end(null)};
  d.onkeydown=e=>{if(input){if(e.key==="Enter"){e.preventDefault();y.click()}}else if(e.key==="y"||e.key==="Y")y.click();else if(e.key==="n"||e.key==="N")n.click()};
  d.showModal();if(input){input.focus();input.setSelectionRange(0,stem(value).length||value.length)}else n.focus()})}
function wrap(text,wide){
  const w=s=>font?[...s.toUpperCase()].reduce((a,c)=>{const i=c.charCodeAt(0)-33;return a+(i>=0&&i<64&&font.widths[i]||4)},0)*2:s.length*9;
  const out=[];let line="";
  for(const word of text.split(" ")){if(line&&w(line+" "+word)>wide){out.push(line);line=word}else line=line?line+" "+word:word}
  out.push(line);return out}
async function act(work,done){
  busy=true;buttons();
  try{await work();face("grin","Done",2500);say(done,"own")}catch(e){face("ouch","That did not work",3000);say(sentence(e.message)+".")}
  busy=false;await refresh()}
// (A mod's choices, saves and progress go by its folder's name.)
const KEEPS=["Its saves and progress stay with the old name.","grey"];
const played=i=>i.k==="maps"||i.k==="mod"||[...items.values()].some(x=>key(x.p).startsWith(key(i.p)+"/")&&(x.k==="maps"||x.k==="mod"));

$("up").onclick=()=>go(up(cwd));
$("new").onclick=async()=>{const n=await ask([["New folder","own"]],"Make it","Cancel","");if(n)act(()=>call("POST",to("mkdir",join(cwd,clean(n,40)))),"Folder made.")};
$("ren").onclick=async()=>{const i=item([...sel][0]),old=base(i.p);
  const n=await ask([["Rename","own"]].concat(played(i)?[KEEPS]:[]),"Rename","Cancel",old);
  if(!n||n===old)return;
  const ext=i.s!==undefined&&(old.match(/\.[^.]+$/)||[""])[0]||"",name=clean(ext&&!n.toLowerCase().endsWith(ext.toLowerCase())?n+ext:n,ext?60:40);
  act(async()=>{await call("POST",to("move",i.p,join(up(i.p),name)));sel.clear()},"Renamed.")};
$("del").onclick=async()=>{const all=[...sel].map(item),bytes=all.reduce((a,i)=>a+size(i),0);
  const what=all.length===1?(all[0].t||base(all[0].p)):all.length+" things";
  const within=all.length===1&&all[0].s===undefined?[...items.values()].filter(x=>key(x.p).startsWith(key(all[0].p)+"/")&&x.k).map(x=>x.t):[];
  const lines=[["Delete "+what+"?","red"],["This frees "+mb(bytes)+" and can't be undone.","grey"]];
  if(new Set(within).size>1)lines.splice(1,0,["With it go "+[...new Set(within)].join(", ")+".","gold"]);
  if(await ask(lines.concat([["Press Y or N.","white"]]),"Yes","No"))act(async()=>{for(const i of all)await call("POST",to("delete",i.p));sel.clear()},"Deleted "+what+".")};
$("get").onclick=()=>{[...sel].forEach((p,n)=>setTimeout(()=>{const a=el("a");a.href=to("get",p);a.download=base(p);a.click()},n*1500))};
async function moveTo(dir){
  const all=[...sel].map(item).filter(i=>i&&!i.x&&!same(up(i.p),dir)&&!same(i.p,dir)&&!key(dir+"/").startsWith(key(i.p)+"/"));
  if(!all.length)return;
  if(all.some(played)&&!await ask([["Move to "+(dir||"WADS")+"?","own"],KEEPS],"Move","Cancel"))return;
  act(async()=>{for(const i of all)await call("POST",to("move",i.p,join(dir,base(i.p))));sel.clear()},"Moved to "+(dir||"WADS")+".")}
// Rows dropped on a folder go there; files from the computer too.
function target(e,dir){
  const ok=x=>!busy&&!stopped;
  e.addEventListener("dragover",x=>{if(!ok(x))return;x.preventDefault();x.stopPropagation();e.classList.add("over")});
  e.addEventListener("dragleave",()=>e.classList.remove("over"));
  e.addEventListener("drop",x=>{x.preventDefault();x.stopPropagation();e.classList.remove("over");document.body.classList.remove("dropping");if(!ok(x))return;
    if(x.dataTransfer.types.includes("text/x-doom"))moveTo(dir);else dropped(x,dir)})}

/* --- sending --- */
async function add(files,dir=cwd){
  if(busy||stopped||!files.length)return;
  busy=true;buttons();
  // (Files for the mod that is open: into its folder, not one of their own.)
  const within=dir&&inside(dir).some(i=>PLAYS.test(i.p)&&i.s!==undefined);
  const jobs=[];
  for(const m of await group(files)){
    const li=el("li"),d=el("div"),note=el("div","sub"),bar=el("div","bar"),fill=el("i");bar.append(fill);bar.style.display="none";
    d.append(px(m.name,"white"),note,bar);li.append(d);$("jobs").append(li);note.textContent="Waiting";jobs.push({m,li,d,note,bar,fill})}
  let last="",good=0;
  for(const {m,li,d,note,bar,fill} of jobs){
    const end=(text,ink,ms)=>{note.className="sub "+ink;note.textContent=text;bar.style.display="none";setTimeout(()=>li.remove(),ms)};
    const fail=t=>{end("Not added: "+sentence(t)+".","red",20000);face("ouch","That did not work",3000);last=m.name+": "+sentence(t)+"."};
    note.textContent="Looking at it";
    await plan(m);
    if(m.error){fail(m.error);continue}
    if(free>=0&&m.size+4194304>free){fail("it needs "+mb(m.size)+", with "+mb(free)+" free");continue}
    // (There already, perhaps in a folder of mods: its files go there.)
    let into=m.sound?"SOUNDFONTS":!m.inFolder||(within&&m.alone)?dir:join(dir,m.name);
    const there=m.sound?item(join("SOUNDFONTS",m.send[0].name)):m.inFolder&&!(within&&m.alone)?[...items.values()].find(i=>i.s===undefined&&same(base(i.p),m.name)):item(join(dir,m.send[0].name));
    if(there){
      if(there.x&&there.s!==undefined){fail("that is one of your games");continue}
      if(!await ask([[m.name+" is already on your PSP.","gold"],["Replace its files?","white"]],"Yes","No")){end("Left as it was.","grey",6000);continue}
      if(there.s===undefined)into=there.p}
    let done=0;bar.style.display="";face("kill","Taking it in");
    try{
      for(const f of m.send){
        const url=to("put",join(into,f.name)),moved=n=>{const t=done+n;fill.style.width=100*t/(m.size||1)+"%";note.textContent=f.name+": "+mb(t)+" of "+mb(m.size)};
        moved(0);
        try{await call("POST",url,f.blob,moved)}catch(e){if(e.said)throw e;await new Promise(y=>setTimeout(y,1500));await call("POST",url,f.blob,moved)}
        done+=f.blob.size}
      good++;end("Added: "+m.what+", "+mb(m.size)+".","gold",8000);say("You got "+m.name+"!","own");face("grin","Got it",3000)}
    catch(e){fail(e.message)}
    await refresh()}
  busy=false;await refresh();
  if(last)say(last,"red",12000)}
async function dropped(e,dir){
  const entries=[...e.dataTransfer.items].map(i=>i.webkitGetAsEntry&&i.webkitGetAsEntry()).filter(Boolean),out=[];
  const plain=[...e.dataTransfer.files].map(f=>({path:f.name,file:f}));
  for(const x of entries)await walk(x,"",out);
  add(entries.length?out:plain,dir)}
$("send").onclick=()=>$("files").click();
$("files").onchange=e=>{add([...e.target.files].map(f=>({path:f.name,file:f})));e.target.value=""};
addEventListener("dragover",e=>{e.preventDefault();if(!busy&&!stopped&&!e.dataTransfer.types.includes("text/x-doom"))document.body.classList.add("dropping")});
addEventListener("dragleave",e=>{if(!e.relatedTarget)document.body.classList.remove("dropping")});
addEventListener("drop",e=>{e.preventDefault();document.body.classList.remove("dropping");if(!busy&&!stopped&&!e.dataTransfer.types.includes("text/x-doom"))dropped(e,cwd)});
addEventListener("beforeunload",e=>{if(busy)e.preventDefault()});

function gone(yes){
  if(yes===stopped)return;
  stopped=yes;
  if(yes){face("dead","Your PSP does not answer");say("Your PSP does not answer. Press START in GET MODS, ADD MODS there again.","red",0)}else{mood=0;look_();say("Connected again.","own")}
  buttons()}
(async()=>{
  await dress();
  for(const [id,text] of [["up","Up"],["new","New folder"],["get","Download"],["ren","Rename"],["del","Delete"],["send","Upload"]])put($(id),px(text,"white"));
  put($("drophint"),px("Drop them here","own",3));
  await refresh();
  if(!stopped)say(touch?"Press Upload to add mods.":"Drop level packs and mods here.","own",6000);
  setInterval(()=>{if(!busy&&!document.hidden&&!$("ask").open)refresh()},10000)})();
</script></body></html>
)HTML";

} // namespace engine::launcher
