#pragma once
#include <pgmspace.h>

// =========================================================================
//  Веб-интерфейс (одна страница, HTML+CSS+JS, хранится во flash)
// =========================================================================
static const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="ru">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<meta name="theme-color" content="#0f1420">
<title>DLC-02 · Панель управления</title>
<style>
*{box-sizing:border-box;margin:0;padding:0}
:root{
 --bg:#0f1420;--card:#161d2e;--card2:#1b2438;--line:#26314a;--txt:#dfe6f3;
 --dim:#8a94a8;--acc:#4f8cff;--ok:#2ecc71;--bad:#e74c3c;--warn:#e67e22;
}
body{background:var(--bg);color:var(--txt);font:14px/1.45 -apple-system,"Segoe UI",Roboto,Arial,sans-serif;padding-bottom:40px}
header{position:sticky;top:0;z-index:10;display:flex;align-items:center;gap:14px;flex-wrap:wrap;
 padding:10px 16px;background:rgba(15,20,32,.92);backdrop-filter:blur(6px);border-bottom:1px solid var(--line)}
header h1{font-size:18px;letter-spacing:.5px}
.sub{color:var(--dim);font-size:12px}
.conn{display:flex;align-items:center;gap:7px;background:var(--card);border:1px solid var(--line);
 border-radius:20px;padding:5px 12px;font-size:12px;color:var(--dim)}
.dot{width:9px;height:9px;border-radius:50%;background:#555;flex:none}
.dot.ok{background:var(--ok);box-shadow:0 0 6px var(--ok)}
.dot.off{background:var(--bad)}
.hbtns{margin-left:auto;display:flex;gap:8px}
.btn{background:var(--card2);color:var(--txt);border:1px solid var(--line);border-radius:8px;
 padding:7px 13px;font-size:13px;cursor:pointer}
.btn:hover{border-color:var(--acc);color:#fff}
.btn.acc{background:var(--acc);border-color:var(--acc);color:#fff}
main{max-width:1100px;margin:0 auto;padding:14px}
.card{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:14px;margin-bottom:14px}
.cardtitle{font-weight:600;margin-bottom:10px}
.hint{color:var(--dim);font-weight:400;font-size:12px;margin-left:8px}
.relayrow{display:flex;gap:12px;flex-wrap:wrap}
.relay{flex:1;min-width:120px;background:var(--card2);border:1px solid var(--line);border-radius:10px;
 padding:12px;display:flex;align-items:center;justify-content:space-between}
.rname{font-size:16px;font-weight:700;color:var(--dim)}
.relay.on .rname{color:var(--ok)}
.relayall{display:flex;gap:8px;margin-top:10px}
.brow{display:flex;gap:8px;align-items:center;flex-wrap:wrap;margin-bottom:10px}
select,input[type=text],input[type=number]{background:#0d1322;color:var(--txt);border:1px solid var(--line);
 border-radius:8px;padding:7px 10px;font-size:13px;outline:none}
select:focus,input:focus{border-color:var(--acc)}
.btn.on{border-color:var(--ok);color:var(--ok)}
.btn.off{border-color:var(--bad);color:var(--bad)}
.tabs{display:flex;gap:6px;margin:16px 0 10px}
.tab{background:none;border:1px solid var(--line);border-radius:8px;padding:7px 14px;color:var(--dim);cursor:pointer;font-size:13px}
.tab.active{background:var(--card);color:var(--txt);border-color:var(--acc)}
.tabpane{display:none}
.tabpane.active{display:block}
.toolbar{display:flex;align-items:center;gap:12px;flex-wrap:wrap;margin-bottom:10px;color:var(--dim);font-size:13px}
.banner{background:#26210f;border:1px solid #5c4d1a;color:#e8c452;border-radius:8px;padding:8px 12px;margin-bottom:10px;font-size:13px}
.pbar{height:8px;background:#0d1322;border-radius:4px;overflow:hidden;margin-top:6px}
.pbar>div{height:100%;background:var(--acc);transition:width .3s}
.grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(225px,1fr));gap:10px}
.lamp{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:11px 12px;display:flex;flex-direction:column;gap:8px}
.lamp.absent{opacity:.45}
.lhead{display:flex;align-items:center;gap:7px}
.chip{background:var(--card2);border:1px solid var(--line);border-radius:6px;padding:1px 7px;font-size:11px;color:var(--acc);font-weight:700;flex:none}
.lname{flex:1;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;font-size:13px}
.pen{background:none;border:none;color:var(--dim);cursor:pointer;font-size:13px;padding:2px}
.pen:hover{color:var(--acc)}
.lctl{display:flex;align-items:center;gap:10px}
.pct{flex:1;text-align:right}
.pct b{font-size:16px}
.pct span{color:var(--dim);font-size:11px;margin-left:6px}
input[type=range]{-webkit-appearance:none;appearance:none;width:100%;height:24px;background:transparent;cursor:pointer}
input[type=range]::-webkit-slider-runnable-track{height:8px;border-radius:4px;background:#232c40}
input[type=range]::-webkit-slider-thumb{-webkit-appearance:none;width:18px;height:18px;border-radius:50%;
 background:var(--acc);margin-top:-5px}
input[type=range]:disabled::-webkit-slider-thumb{background:#3a4458}
input[type=range]::-moz-range-track{height:8px;border-radius:4px;background:#232c40}
input[type=range]::-moz-range-thumb{width:18px;height:18px;border:none;border-radius:50%;background:var(--acc)}
.sw{position:relative;display:inline-block;width:42px;height:23px;flex:none}
.sw input{opacity:0;width:0;height:0}
.sw span{position:absolute;inset:0;background:#2a3245;border-radius:23px;transition:.18s;cursor:pointer}
.sw span:before{content:"";position:absolute;width:17px;height:17px;left:3px;top:3px;background:#8a94a8;border-radius:50%;transition:.18s}
.sw input:checked+span{background:var(--ok)}
.sw input:checked+span:before{transform:translateX(19px);background:#fff}
.sw input:disabled+span{opacity:.35}
.scenes{display:flex;gap:5px;flex-wrap:wrap;align-items:center;margin-top:6px;color:var(--dim);font-size:12px}
.sbtn{width:28px;height:26px;background:var(--card2);border:1px solid var(--line);border-radius:6px;color:var(--txt);cursor:pointer;font-size:12px}
.sbtn:hover{border-color:var(--acc)}
.gwrap{display:grid;grid-template-columns:repeat(auto-fit,minmax(260px,1fr));gap:12px}
.gcol h3{margin:4px 0 8px;font-size:14px;color:var(--acc)}
.gcol .grid{grid-template-columns:repeat(auto-fill,minmax(120px,1fr))}
.gcol .lamp{padding:8px 10px;gap:6px}
.gcol .lname{font-size:12px}
.console{display:grid;grid-template-columns:repeat(auto-fit,minmax(120px,1fr));gap:8px;margin-bottom:10px}
.ck{display:flex;align-items:center;gap:5px;font-size:12px;color:var(--dim)}
pre{background:#0d1322;border:1px solid var(--line);border-radius:8px;padding:10px;font-size:12px;
 white-space:pre-wrap;word-break:break-word;min-height:44px;color:#b8c4dc}
.hintbox{color:var(--dim);font-size:12px;margin-top:8px}
.hintbox code{background:#0d1322;padding:1px 5px;border-radius:4px;color:#9fb6e0}
.modal{position:fixed;inset:0;background:rgba(5,8,16,.72);display:none;align-items:center;justify-content:center;z-index:50;padding:14px}
.modal.open{display:flex}
.mbox{background:var(--card);border:1px solid var(--line);border-radius:14px;max-width:540px;width:100%;
 padding:18px;max-height:92vh;overflow:auto}
.mbox h2{font-size:16px;margin-bottom:12px}
.mrow{display:flex;align-items:center;gap:8px;margin-bottom:9px;flex-wrap:wrap}
.mrow label:first-child{width:190px;color:var(--dim);font-size:13px;flex:none}
.mrow input[type=text],.mrow input[type=number],.mrow select{flex:1;min-width:110px}
.msec{border-top:1px solid var(--line);margin-top:12px;padding-top:12px;color:var(--dim);font-size:12px}
.mact{display:flex;gap:8px;margin-top:14px;justify-content:flex-end}
.toast{position:fixed;left:50%;bottom:18px;transform:translateX(-50%) translateY(20px);background:var(--card2);
 border:1px solid var(--acc);border-radius:10px;padding:9px 16px;font-size:13px;opacity:0;pointer-events:none;transition:.25s;z-index:99}
.toast.show{opacity:1;transform:translateX(-50%) translateY(0)}
.toast.bad{border-color:var(--bad)}
footer{max-width:1100px;margin:0 auto;padding:0 14px;color:var(--dim);font-size:11px}
@media (max-width:620px){.hbtns{margin-left:0;width:100%}}
</style>
</head>
<body>
<header>
 <div><h1>DLC-02</h1><span class="sub">DALI · Modbus TCP панель</span></div>
 <div class="conn"><span class="dot" id="connDot"></span><span id="connText">Подключение…</span></div>
 <div class="hbtns">
  <button class="btn" onclick="openScan()">&#128269; Сканирование</button>
  <button class="btn" onclick="openSettings()">&#9881; Настройки</button>
 </div>
</header>
<main>
 <section class="card">
  <div class="cardtitle">Реле DLC-02 <span class="hint">регистры 33001 (чтение) / 43001 (запись)</span></div>
  <div class="relayrow" id="relayRow"></div>
  <div class="relayall">
   <button class="btn on" onclick="relayAll(1)">Включить все</button>
   <button class="btn off" onclick="relayAll(0)">Выключить все</button>
  </div>
 </section>

 <section class="card">
  <div class="cardtitle">Общее управление светильниками <span class="hint">broadcast DALI через 41001</span></div>
  <div class="brow">
   <select id="bcastBus">
    <option value="a">Шина A</option>
    <option value="b">Шина B</option>
    <option value="ab">Обе шины</option>
   </select>
   <button class="btn on" onclick="bcastPower(1)">Включить</button>
   <button class="btn off" onclick="bcastPower(0)">Выключить</button>
   <span style="color:var(--dim)">Яркость:</span>
   <input type="range" id="bcastDim" min="0" max="100" value="80" style="width:160px">
   <button class="btn acc" onclick="bcastDimSend()">Применить</button>
  </div>
  <div class="scenes" id="sceneRow"></div>
 </section>

 <nav class="tabs">
  <button class="tab active" data-tab="lamps">Светильники</button>
  <button class="tab" data-tab="groups">Группы</button>
  <button class="tab" data-tab="raw">Консоль DALI</button>
 </nav>

 <section id="tab-lamps" class="tabpane active">
  <div class="toolbar">
   <label class="ck"><input type="checkbox" id="showAll" onchange="renderLamps()"> показывать все адреса (0–63)</label>
   <span id="lampCount"></span>
  </div>
  <div class="banner" id="scanBanner" style="display:none"></div>
  <div class="grid" id="lampGrid"></div>
 </section>

 <section id="tab-groups" class="tabpane">
  <div class="toolbar">Команды группе отправляются на адрес 0x80+N (регистр 41001). Состояние группы не опрашивается — переключатели показывают последний отправленный приказ.</div>
  <div class="gwrap">
   <div class="gcol"><h3>Шина A</h3><div class="grid" id="gA"></div></div>
   <div class="gcol"><h3>Шина B</h3><div class="grid" id="gB"></div></div>
  </div>
 </section>

 <section id="tab-raw" class="tabpane">
  <div class="card">
   <div class="cardtitle">Прозрачная передача DALI-команды <span class="hint">регистры 40001 → ответ 30001</span></div>
   <div class="console">
    <div><label class="ck">Шина</label>
     <select id="rawBus" style="width:100%"><option value="1">A</option><option value="2">B</option></select></div>
    <div><label class="ck">Режим</label>
     <select id="rawMode" style="width:100%"><option value="0">16 бит</option><option value="1">24 бита</option></select></div>
    <div><label class="ck">DATA_HI (hex)</label><input type="text" id="rawHi" value="00" style="width:100%"></div>
    <div><label class="ck">DATA_MI (hex)</label><input type="text" id="rawMi" value="00" style="width:100%"></div>
    <div><label class="ck">DATA_LO (hex)</label><input type="text" id="rawLo" value="A0" style="width:100%"></div>
    <div><label class="ck">DTR0</label><input type="text" id="rawD0" value="00" style="width:100%"></div>
    <div><label class="ck">DTR1</label><input type="text" id="rawD1" value="00" style="width:100%"></div>
    <div><label class="ck">DTR2</label><input type="text" id="rawD2" value="00" style="width:100%"></div>
    <div><label class="ck">Device Type</label><input type="number" id="rawDT" value="0" min="0" max="8" style="width:100%"></div>
   </div>
   <div style="display:flex;gap:14px;flex-wrap:wrap;margin-bottom:10px">
    <label class="ck"><input type="checkbox" id="cD0"> послать DTR0</label>
    <label class="ck"><input type="checkbox" id="cD1"> послать DTR1</label>
    <label class="ck"><input type="checkbox" id="cD2"> послать DTR2</label>
    <label class="ck"><input type="checkbox" id="cDT"> послать Device Type</label>
    <label class="ck"><input type="checkbox" id="rawTwice"> дважды</label>
   </div>
   <button class="btn acc" onclick="rawSend()">Отправить</button>
   <pre id="rawOut">Ответ появится здесь…</pre>
   <div class="hintbox">
    Примеры для адреса 5, шина A (адресный байт = адрес×2):
    <code>MI=0A LO=A0</code> — опрос текущего уровня; <code>MI=0B LO=7F</code> — яркость 50%;
    <code>MI=0A LO=00</code> — выкл; <code>MI=0A LO=01</code> — вкл; <code>MI=0A LO=A2</code> — min-уровень.<br>
    Статус ответа: 0 = светильник не ответил, 1 = OK (байт ответа = DATA_LO), 2 = OK 16 бит, 7 = ошибка шины.
   </div>
  </div>
 </section>
</main>
<footer>DLC-02 Web Panel · Modbus TCP :502 · Unit 255 · DALI 0–254 (0 = выключено)</footer>

<!-- ================= Модальное окно сканирования ================= -->
<div class="modal" id="scanModal">
 <div class="mbox">
  <h2>Сканирование DALI-шины</h2>
  <p style="color:var(--dim);font-size:13px;margin-bottom:10px">
   Панель по очереди запрашивает уровень яркости у адресов 0–63 на каждой шине
   (команда QUERY ACTUAL LEVEL через регистры 42001/32001). Кто ответил — тот и есть на шине.
   Длительность ~15–40 с.</p>
  <div class="mrow">
   <label>Шины</label>
   <label class="ck"><input type="checkbox" id="scA" checked> A</label>
   <label class="ck"><input type="checkbox" id="scB" checked> B</label>
  </div>
  <button class="btn acc" onclick="startScan()">Начать сканирование</button>
  <div class="pbar" style="margin-top:12px"><div id="scProg" style="width:0%"></div></div>
  <div id="scText" style="color:var(--dim);font-size:13px;margin-top:6px"></div>
  <div class="mact">
   <button class="btn" onclick="clearScan()">Сбросить результаты</button>
   <button class="btn" onclick="closeModal('scanModal')">Закрыть</button>
  </div>
 </div>
</div>

<!-- ================= Модальное окно настроек ================= -->
<div class="modal" id="setModal">
 <div class="mbox">
  <h2>Настройки</h2>
  <div class="mrow"><label>IP контроллера DLC-02</label><input type="text" id="sDlcIp"></div>
  <div class="mrow"><label>Modbus порт</label><input type="number" id="sDlcPort" min="1" max="65535"></div>
  <div class="mrow"><label>Slave ID (Unit)</label><input type="number" id="sDlcUnit" min="1" max="255"></div>
  <div class="mrow"><label>Опрос реле, мс</label><input type="number" id="sPoll" min="200" max="60000" step="100"></div>
  <div class="mrow"><label>Скан при старте</label><label class="ck"><input type="checkbox" id="sAuto"> автоматически искать светильники</label></div>
  <div class="msec">Сеть панели (WT32-ETH01). Пусто = DHCP. Изменения вступят после перезагрузки.</div>
  <div class="mrow"><label>Статический IP</label><label class="ck"><input type="checkbox" id="sStatic"> использовать</label></div>
  <div class="mrow"><label>IP панели</label><input type="text" id="sPIp" placeholder="192.168.1.99"></div>
  <div class="mrow"><label>Шлюз</label><input type="text" id="sPGw" placeholder="192.168.1.1"></div>
  <div class="mrow"><label>Маска</label><input type="text" id="sPMask"></div>
  <div class="mact">
   <button class="btn" onclick="doReboot()">Перезагрузить</button>
   <button class="btn acc" onclick="saveSettings()">Сохранить</button>
  </div>
 </div>
</div>

<div class="toast" id="toast"></div>

<script>
'use strict';
const $=s=>document.querySelector(s), $$=s=>document.querySelectorAll(s);
let S=null, CFG={names:{}}, prevScan={active:false};
const guard=new Map();
const gSet=(k,ms=3000)=>guard.set(k,Date.now()+ms);
const gHas=k=>{const t=guard.get(k); if(t&&Date.now()<t)return true; guard.delete(k); return false;};
const pct=l=>Math.round(l*100/254);
const esc=s=>String(s).replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));

async function api(p,b){
 const o=b?{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(b)}:{};
 const r=await fetch(p,o);
 const j=await r.json();
 if(!r.ok||j.ok===false) throw new Error(j&&j.err?j.err:'HTTP '+r.status);
 return j;
}
function toast(m,bad){const t=$('#toast');t.textContent=m;t.className='toast show'+(bad?' bad':'');
 clearTimeout(t._t);t._t=setTimeout(()=>t.className='toast',2600);}
function closeModal(id){$('#'+id).classList.remove('open');}

/* ---------- связь ---------- */
function setConn(on,txt){$('#connDot').className='dot '+(on?'ok':'off');$('#connText').textContent=txt;}
function updateConn(s){
 if(s.online) setConn(true,'DLC-02: '+s.dip+':'+s.dport);
 else setConn(false,'Нет связи с DLC-02');
}

/* ---------- реле ---------- */
function buildRelays(){
 const r=$('#relayRow');
 for(let i=0;i<4;i++){
  const d=document.createElement('div');d.className='relay';d.id='relC'+i;
  d.innerHTML='<span class="rname">K'+(i+1)+'</span><label class="sw"><input type="checkbox" id="rel'+i+'"><span></span></label>';
  r.appendChild(d);
  $('#rel'+i).onchange=e=>relayToggle(i,e.target.checked);
 }
}
function updateRelays(s){
 for(let i=0;i<4;i++){
  const el=$('#rel'+i); if(!el)continue;
  if(!gHas('r'+i)) el.checked=!!s.relays[i];
  $('#relC'+i).classList.toggle('on',!!s.relays[i]);
 }
}
async function relayToggle(i,on){gSet('r'+i,2500);try{await api('/api/relay',{idx:i,on:on?1:0});}catch(e){toast(e.message,1);}}
async function relayAll(on){for(let i=0;i<4;i++)gSet('r'+i,2500);try{await api('/api/relayAll',{on:on?1:0});}catch(e){toast(e.message,1);}}

/* ---------- светильники ---------- */
let lastMasks='';
function renderLamps(){
 const g=$('#lampGrid');g.innerHTML='';
 const showAll=$('#showAll').checked;let count=0,cntA=0,cntB=0;
 for(const b of ['a','b']){
  for(let a=0;a<64;a++){
   const present=S&&S.masks&&S.masks[b][a];
   if(present){count++; b==='a'?cntA++:cntB++;}
   if(!present&&!showAll)continue;
   g.appendChild(lampCard(b,a,present));
  }
 }
 $('#lampCount').textContent='Найдено: '+count+' (A: '+cntA+' · B: '+cntB+')';
}
function lampCard(b,a,present){
 const d=document.createElement('div');
 d.className='lamp'+(present?'':' absent');
 d.id='lamp-'+b+a;
 const nm=(CFG.names[b+a])||('Светильник '+b.toUpperCase()+a);
 d.innerHTML=
  '<div class="lhead"><span class="chip">'+b.toUpperCase()+a+'</span>'+
  '<span class="lname" id="name-'+b+a+'">'+esc(nm)+'</span>'+
  '<button class="pen" title="Переименовать">&#9998;</button>'+
  '<span class="dot" id="dot-'+b+a+'"></span></div>'+
  '<div class="lctl"><label class="sw"><input type="checkbox" id="sw-'+b+a+'"><span></span></label>'+
  '<div class="pct"><b id="pct-'+b+a+'">—</b><span id="lvl-'+b+a+'"></span></div></div>'+
  '<input type="range" class="dim" id="dim-'+b+a+'" min="0" max="100" value="0">';
 d.querySelector('.pen').onclick=()=>editName(b,a);
 const sw=d.querySelector('#sw-'+b+a);
 sw.onchange=e=>lampPower(b,a,e.target.checked);
 const rg=d.querySelector('#dim-'+b+a);
 rg.oninput=()=>{gSet(b+a,1500);$('#pct-'+b+a).textContent=rg.value+'%';$('#lvl-'+b+a).textContent='отправка…';};
 rg.onchange=()=>{const lv=Math.round(+rg.value*254/100);lampDim(b,a,lv);};
 return d;
}
function updOne(b,a,level){
 const p=$('#pct-'+b+a),lv=$('#lvl-'+b+a),rg=$('#dim-'+b+a),sw=$('#sw-'+b+a);
 if(!p)return;
 const pc=pct(level);
 p.textContent=pc+'%';lv.textContent=level+'/254';rg.value=pc;sw.checked=level>0;
}
function updateLamps(s){
 if(!s.masks)return;
 const ms=s.masks.a.join(',')+s.masks.b.join(',');
 if(ms!==lastMasks){lastMasks=ms;renderLamps();}
 for(const b of ['a','b'])for(let a=0;a<64;a++){
  const box=document.getElementById('lamp-'+b+a); if(!box)continue;
  const present=s.masks[b][a], l=s.lamps[b][a];
  box.classList.toggle('absent',!present);
  const dot=$('#dot-'+b+a);
  if(!present){
   $('#sw-'+b+a).disabled=true;$('#dim-'+b+a).disabled=true;
   $('#pct-'+b+a).textContent='—';$('#lvl-'+b+a).textContent='нет ответа';
   $('#sw-'+b+a).checked=false;dot.className='dot off';continue;
  }
  $('#sw-'+b+a).disabled=false;$('#dim-'+b+a).disabled=false;
  dot.className='dot '+(s.online?'ok':'off');
  if(!gHas(b+a)&&l>=0) updOne(b,a,l);
  else if(l<0){$('#pct-'+b+a).textContent='—';$('#lvl-'+b+a).textContent='опрос…';}
 }
}
async function lampPower(b,a,on){
 gSet(b+a,3500);
 try{const r=await api('/api/lampPower',{bus:b,addr:a,on:on?1:0});
  if(r.level>=0){gSet(b+a,3500);updOne(b,a,r.level);} }
 catch(e){toast(e.message,1);}
}
async function lampDim(b,a,level){
 gSet(b+a,4000);
 try{await api('/api/lamp',{bus:b,addr:a,level:level});}
 catch(e){toast(e.message,1);}
}
async function editName(b,a){
 const cur=CFG.names[b+a]||'';
 const n=prompt('Имя светильника '+b.toUpperCase()+a+':',cur);
 if(n===null)return;
 try{await api('/api/name',{bus:b,addr:a,name:n});
  CFG.names[b+a]=n;
  const el=document.getElementById('name-'+b+a);
  if(el)el.textContent=n||('Светильник '+b.toUpperCase()+a);
  toast('Имя сохранено');
 }catch(e){toast(e.message,1);}
}

/* ---------- группы и broadcast ---------- */
function buildGroups(){
 for(const b of ['a','b']){
  const c=$('#g'+b.toUpperCase());
  for(let g=0;g<16;g++){
   const d=document.createElement('div');d.className='lamp';
   d.innerHTML='<div class="lhead"><span class="chip">'+b.toUpperCase()+'G'+g+'</span><span class="lname">Группа '+g+'</span></div>'+
    '<div class="lctl"><label class="sw"><input type="checkbox" id="gs-'+b+g+'"><span></span></label></div>'+
    '<input type="range" id="gd-'+b+g+'" min="0" max="100" value="0">';
   c.appendChild(d);
   $('#gs-'+b+g).onchange=e=>groupPower(b,g,e.target.checked);
   $('#gd-'+b+g).onchange=()=>groupDim(b,g,Math.round(+$('#gd-'+b+g).value*254/100));
  }
 }
}
async function groupPower(b,g,on){try{await api('/api/group',{bus:b,group:g,on:on?1:0});}catch(e){toast(e.message,1);}}
async function groupDim(b,g,lv){try{await api('/api/group',{bus:b,group:g,level:lv});}catch(e){toast(e.message,1);}}
function buildScenes(){
 const r=$('#sceneRow');
 const sp=document.createElement('span');sp.textContent='Сцены 0–15:';r.appendChild(sp);
 for(let i=0;i<16;i++){
  const b=document.createElement('button');b.className='sbtn';b.textContent=i;
  b.onclick=()=>sceneGo(i);r.appendChild(b);
 }
}
async function sceneGo(sc){try{await api('/api/bcast',{bus:$('#bcastBus').value,scene:sc});toast('Сцена '+sc+' отправлена');}catch(e){toast(e.message,1);}}
async function bcastPower(on){try{await api('/api/bcast',{bus:$('#bcastBus').value,on:on?1:0});toast('Команда отправлена');}catch(e){toast(e.message,1);}}
async function bcastDimSend(){try{const v=+$('#bcastDim').value;await api('/api/bcast',{bus:$('#bcastBus').value,level:Math.round(v*254/100)});toast('Яркость '+v+'% отправлена');}catch(e){toast(e.message,1);}}

/* ---------- сканирование ---------- */
function openScan(){$('#scanModal').classList.add('open');}
async function startScan(){
 const b=($('#scA').checked?'a':'')+($('#scB').checked?'b':'');
 if(!b){toast('Выберите хотя бы одну шину',1);return;}
 try{await api('/api/scan',{buses:b});toast('Сканирование запущено');}
 catch(e){toast(e.message,1);}
}
async function clearScan(){
 try{await api('/api/maskClear',{bus:'ab'});toast('Результаты сканирования сброшены');renderLamps();}
 catch(e){toast(e.message,1);}
}
function updateScan(s){
 const sc=s.scan,bn=$('#scanBanner');
 if(sc.active){
  const busN=sc.bus==1?'A':(sc.bus==2?'B':'…');
  bn.style.display='block';
  bn.innerHTML='&#8987; Сканирование: шина '+busN+', адрес '+sc.addr+'/64 · найдено: A '+sc.foundA+' · B '+sc.foundB+
   '<div class="pbar"><div style="width:'+sc.progress+'%"></div></div>';
 }else bn.style.display='none';
 if(prevScan.active&&!sc.active){
  renderLamps();
  if(sc.err)toast('Сканирование прервано: нет связи с DLC-02',1);
  else toast('Готово! Найдено светильников: '+(sc.foundA+sc.foundB));
 }
 if($('#scanModal').classList.contains('open')){
  $('#scProg').style.width=sc.progress+'%';
  $('#scText').textContent=sc.active?
   ('Шина '+(sc.bus==1?'A':sc.bus==2?'B':'…')+' · адрес '+sc.addr+'/64 · найдено A: '+sc.foundA+', B: '+sc.foundB):
   (prevScan.active?('Завершено. Найдено A: '+sc.foundA+', B: '+sc.foundB):'Сканирование не запущено');
 }
 prevScan={active:sc.active,err:sc.err};
}

/* ---------- консоль DALI ---------- */
async function rawSend(){
 const hx=x=>{x=String(x).trim();if(!/^[0-9a-fA-F]{1,2}$/.test(x))throw new Error('Нужен HEX-байт: '+x);return parseInt(x,16);};
 try{
  const body={
   bus:+$('#rawBus').value, mode:+$('#rawMode').value,
   hi:hx($('#rawHi').value), mi:hx($('#rawMi').value), lo:hx($('#rawLo').value),
   dtr0:hx($('#rawD0').value), dtr1:hx($('#rawD1').value), dtr2:hx($('#rawD2').value),
   devType:+$('#rawDT').value||0,
   useD0:$('#cD0').checked?1:0, useD1:$('#cD1').checked?1:0, useD2:$('#cD2').checked?1:0,
   useDT:$('#cDT').checked?1:0, twice:$('#rawTwice').checked?1:0
  };
  const r=await api('/api/raw',body);
  $('#rawOut').textContent=rawDecode(r);
 }catch(e){toast(e.message,1);}
}
function rawDecode(r){
 if(!r.ok)return 'ОШИБКА: '+(r.err||'нет ответа от DLC-02');
 const h=v=>v.toString(16).toUpperCase().padStart(2,'0');
 let s='Статус DALI: ';
 s+= r.status===0?'0 — светильник НЕ ответил':
     r.status===1?'1 — OK, 8-бит ответ':
     r.status===2?'2 — OK, 16-бит ответ':
     r.status===3?'3 — OK, 24-бит ответ':
     r.status===7?'7 — ошибка шины DALI':('код '+r.status);
 s+='\nДанные: '+h(r.b[0])+' '+h(r.b[1])+' '+h(r.b[2]);
 if(r.status===1)s+='\nОтвет светильника: 0x'+h(r.b[2])+' ('+r.b[2]+')';
 if(r.status===2)s+='\nОтвет светильника: 0x'+h(r.b[1])+h(r.b[2]);
 return s;
}

/* ---------- настройки ---------- */
async function openSettings(){
 $('#setModal').classList.add('open');
 try{CFG=Object.assign({names:{}},await api('/api/config'));fillSet(CFG);}
 catch(e){toast(e.message,1);}
}
function fillSet(c){
 $('#sDlcIp').value=c.dlcIp;$('#sDlcPort').value=c.dlcPort;$('#sDlcUnit').value=c.dlcUnit;
 $('#sPoll').value=c.pollMs;$('#sAuto').checked=c.autoScan;
 $('#sStatic').checked=c.useStatic;$('#sPIp').value=c.panelIp;$('#sPGw').value=c.panelGw;$('#sPMask').value=c.panelMask;
}
async function saveSettings(){
 const body={
  dlcIp:$('#sDlcIp').value.trim(),dlcPort:+$('#sDlcPort').value||502,
  dlcUnit:+$('#sDlcUnit').value||255,pollMs:+$('#sPoll').value||1000,
  autoScan:$('#sAuto').checked?1:0,
  useStatic:$('#sStatic').checked?1:0,
  panelIp:$('#sPIp').value.trim(),panelGw:$('#sPGw').value.trim(),panelMask:$('#sPMask').value.trim()
 };
 try{
  const r=await api('/api/config',body);
  toast('Настройки сохранены');
  if(body.useStatic&&confirm('Статический IP применится после перезагрузки панели. Перезагрузить сейчас?'))doReboot();
 }catch(e){toast(e.message,1);}
}
async function doReboot(){
 try{await api('/api/reboot',{});}catch(e){}
 toast('Панель перезагружается…');
 setTimeout(()=>location.reload(),5000);
}

/* ---------- табы ---------- */
$$('.tab').forEach(t=>t.onclick=()=>{
 $$('.tab').forEach(x=>x.classList.remove('active'));
 t.classList.add('active');
 $$('.tabpane').forEach(x=>x.classList.remove('active'));
 $('#tab-'+t.dataset.tab).classList.add('active');
});

/* ---------- главный цикл ---------- */
async function refresh(){
 try{
  const s=await api('/api/status');
  S=s;updateConn(s);updateRelays(s);updateLamps(s);updateScan(s);
 }catch(e){
  if($('#connDot'))setConn(false,'Нет связи с панелью');
 }
}
(async function init(){
 buildRelays();buildGroups();buildScenes();
 try{CFG=Object.assign({names:{}},await api('/api/config'));}catch(e){}
 renderLamps();
 refresh();
 setInterval(refresh,1000);
})();
</script>
</body>
</html>
)rawliteral";
