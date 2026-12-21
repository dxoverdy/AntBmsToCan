/*
WebPanel.cpp - see WebPanel.h.  The page, screen mirror, keys, WiFi and firmware upload are
AlphaRTU2TCP's; the settings, status and BMS/CAN endpoints are AntBmsToCan's own.
*/
#include "WebPanel.h"

#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>

#include "config.h"
#include "secrets.h"
#include "Battery.h"
#include "Buttons.h"
#include "Display.h"
#include "Log.h"
#include "ModbusTcp.h"
#include "Net.h"
#include "Settings.h"
#include "Timing.h"

#ifndef WEB_PASSWORD
#define WEB_PASSWORD OTA_PASSWORD
#endif

namespace diag
{
	uint32_t starts();
	uint32_t powerLosses();
	uint32_t brownouts();
	uint32_t crashes();
}

namespace
{
	WebServer server(WEB_PORT);
	bool started = false;
	bool restartPending = false;
	uint32_t restartAt = 0;

	// The page: the screen drawn on a canvas from /api/screen, the seven buttons, a live summary,
	// the settings (built from /api/settings?meta=1), WiFi and firmware upload.
	const char PAGE[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>AntBmsToCan</title>
<style>
:root{color-scheme:dark}
body{margin:0;min-height:100vh;display:flex;flex-direction:column;align-items:center;
 background:#16181c;color:#cfd6df;font:15px system-ui,sans-serif;gap:18px;padding:18px 0 40px}
h1{font-size:17px;font-weight:600;margin:0;letter-spacing:.02em}
.box{background:#22262d;border-radius:18px;padding:18px 18px 22px;box-shadow:0 8px 30px #0008;display:flex;flex-direction:column;align-items:center;gap:20px}
.oled{background:#05070a;padding:12px;border-radius:8px;border:2px solid #333a44}
canvas{display:block;width:min(512px,86vw);aspect-ratio:2/1;image-rendering:pixelated}
.asleep canvas{opacity:.25}
.pad{display:grid;grid-template-columns:repeat(3,64px);grid-template-rows:repeat(3,64px);gap:8px}
button{border:0;border-radius:50%;background:#3a414c;color:#e8edf3;font-size:20px;cursor:pointer;touch-action:manipulation}
button:active{background:#5a6474}
.mid{border-radius:50%;background:#4b5563;font-size:13px}
.row{display:flex;gap:14px}
.row button{border-radius:22px;width:96px;height:44px;font-size:14px}
#st{font-size:13px;color:#8b95a3;min-height:1.2em;text-align:center}
details{width:min(548px,92vw);background:#22262d;border-radius:12px;padding:10px 16px}
summary{cursor:pointer;font-weight:600}
.f{display:grid;grid-template-columns:auto 1fr;gap:8px 10px;align-items:center;margin:12px 0 6px}
input,select{background:#16181c;color:#e8edf3;border:1px solid #3a414c;border-radius:6px;padding:7px;font:inherit;min-width:0}
.acts{display:flex;gap:10px;flex-wrap:wrap;margin:8px 0}
.acts button,.set button{border-radius:8px;padding:8px 14px;font-size:14px}
.note{font-size:13px;color:#8b95a3;min-height:1.2em}
table{border-collapse:collapse;width:100%;margin:10px 0;font-variant-numeric:tabular-nums}
td{padding:3px 6px;border-bottom:1px solid #2c313a}td:last-child{text-align:right}
h2{font-size:14px;margin:16px 0 4px;color:#e8edf3}
.set{border-bottom:1px solid #2c313a;padding:10px 0}
.set .top{display:flex;gap:10px;align-items:center;flex-wrap:wrap}
.set label{flex:1 1 140px;font-weight:600}
.set input{width:110px}
.set .help{font-size:13px;color:#8b95a3;margin-top:6px;line-height:1.35}
.set .msg{font-size:13px;color:#9fd49f}
@media (prefers-reduced-motion:reduce){*{transition:none}}
</style></head><body>
<h1 id="ttl">AntBmsToCan</h1>
<div class="box">
 <div class="oled" id="o"><canvas id="c" width="128" height="64"></canvas></div>
 <div class="pad">
  <span></span><button data-k="up" aria-label="Up">&#9650;</button><span></span>
  <button data-k="left" aria-label="Left">&#9664;</button><button class="mid" data-k="mid">MID</button><button data-k="right" aria-label="Right">&#9654;</button>
  <span></span><button data-k="down" aria-label="Down">&#9660;</button><span></span>
 </div>
 <div class="row"><button data-k="set">SET</button><button data-k="back">RST</button></div>
</div>
<div id="st"></div>
<details id="live" open><summary>Live</summary><table id="lt"></table>
 <div class="acts"><button id="rc">Reset counters</button><button id="rs">Restart</button></div></details>
<details id="sets"><summary>Settings</summary><div id="sl" class="note">Loading...</div></details>
<details id="wifi"><summary>WiFi and device name</summary>
 <div class="f">
  <label for="wn">Device name</label><input id="wn" maxlength="31" autocomplete="off">
  <label for="ws">Network</label><input id="ws" maxlength="32" autocomplete="off">
  <label for="nets" hidden>In range</label><select id="nets" hidden></select>
  <label for="wp">Password</label><input id="wp" type="password" maxlength="64" placeholder="unchanged" autocomplete="new-password">
 </div>
 <div class="acts"><button id="scan">Find networks</button><button id="join">Connect</button><button id="wclr">Clear</button></div>
 <div class="note" id="wst"></div>
 <div class="note">Connect tries the new details and goes back to the current network if they don't work within 25 seconds.  Clear forgets the saved network and name and goes back to the network built in to the firmware.  The battery side keeps running throughout.</div>
</details>
<details><summary>Firmware update</summary>
 <div class="acts"><input type="file" id="fw" accept=".bin"><button id="up">Install</button></div>
 <div class="note" id="ust">A firmware.bin built for this board (.pio/build/esp32/firmware.bin).  The box restarts when it's done (CAN stops for a few seconds).</div>
</details>
<script>
{
const $=i=>document.getElementById(i);
const c=$('c'),x=c.getContext('2d'),img=x.createImageData(128,64),st=$('st'),o=$('o');
let frame='',busy=false;
async function poll(){
 if(busy)return;busy=true;
 try{
  const r=await fetch('/api/screen',{cache:'no-store'});
  if(r.status==404){st.textContent='No OLED fitted - the screen view needs one.';busy=false;return;}
  const awake=r.headers.get('X-Awake')=='1',f=r.headers.get('X-Frame');
  o.classList.toggle('asleep',!awake);
  st.textContent=awake?'':'Screen asleep - press any button to wake it';
  if(f!==frame){
   frame=f;const b=new Uint8Array(await r.arrayBuffer());
   for(let y=0;y<64;y++)for(let i=0;i<128;i++){const on=(b[i+(y>>3)*128]>>(y&7))&1,p=(y*128+i)*4;
    img.data[p]=on?235:5;img.data[p+1]=on?245:8;img.data[p+2]=on?255:12;img.data[p+3]=255;}
   x.putImageData(img,0,0);
  }
 }catch(e){st.textContent='Not connected...';}
 busy=false;
}
async function press(k){try{await fetch('/api/key?k='+k,{method:'POST'});}catch(e){} setTimeout(poll,120);}
document.querySelectorAll('button[data-k]').forEach(b=>b.addEventListener('click',()=>press(b.dataset.k)));
const keys={ArrowUp:'up',ArrowDown:'down',ArrowLeft:'left',ArrowRight:'right',Enter:'set',' ':'mid',Escape:'back',Backspace:'back'};
document.addEventListener('keydown',e=>{if(e.target.tagName=='INPUT'||e.target.tagName=='SELECT')return;const k=keys[e.key];if(k){e.preventDefault();press(k);}});
poll();setInterval(poll,400);

// Live summary
const esc=s=>String(s).replace(/[&<>"]/g,ch=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[ch]));
async function live(){
 if(!$('live').open)return;
 try{const j=await(await fetch('/api/status',{cache:'no-store'})).json(),b=j.battery,n=j.can;
  $('ttl').textContent=j.deviceName;
  const rows=[['Battery',b.valid?b.soc+'% &nbsp; '+b.volts.toFixed(1)+' V &nbsp; '+b.amps.toFixed(1)+' A':(b.ageSeconds<0?'no BMS data yet':'BMS data '+b.ageSeconds+'s old')],
   ['Cells',b.valid?(b.minCellMv/1000).toFixed(3)+' - '+(b.maxCellMv/1000).toFixed(3)+' V':''],
   ['Inverter',esc(n.inverter)+' ('+n.kbps+' kbit/s)'],['CAN',esc(n.state)+(n.state=='sending'?' '+n.lastSent+'/'+n.lastTotal:'')],
   ['Inverter heard',n.inverterAgeSeconds<0?'never':n.inverterAgeSeconds.toFixed(1)+' s ago'],
   ['Cycles ok / failed',n.cyclesOk+' / '+n.cyclesFailed],['Test battery / CAN paused',(j.testBattery?'ON':'off')+' / '+(j.canPaused?'PAUSED':'no')],
   ['Uptime',Math.floor(j.uptimeSeconds/3600)+' h '+Math.floor(j.uptimeSeconds%3600/60)+' m'],['WiFi',j.wifiRssi+' dBm, '+esc(j.ip)]];
  $('lt').innerHTML=rows.map(r=>'<tr><td>'+r[0]+'</td><td>'+r[1]+'</td></tr>').join('');}catch(e){}
}
live();setInterval(live,2000);
$('rc').onclick=async()=>{if(confirm('Zero the BMS and CAN counters?'))await fetch('/api/counters/reset',{method:'POST'});live();};
$('rs').onclick=async()=>{if(confirm('Restart AntBmsToCan?  CAN stops for a few seconds.'))await fetch('/api/restart',{method:'POST'});};

// Settings, built from the same table as the panel's menu
let meta=[];
function shown(s,raw){const p=Math.pow(10,s.decimals);return s.decimals?(raw/p).toFixed(s.decimals):String(raw);}
async function loadSettings(){
 try{meta=(await(await fetch('/api/settings?meta=1',{cache:'no-store'})).json()).settings;}catch(e){$('sl').textContent='Could not load the settings';return;}
 let h='',group='';
 meta.forEach((s,i)=>{
  if(s.group!==group){group=s.group;h+='<h2>'+esc(group)+(group=='Debugging'?' (not kept: back to default at every restart)':'')+'</h2>';}
  let input;
  if(s.type=='choice')input='<select id="v'+i+'">'+s.choices.map((c,k)=>'<option value="'+(k+s.min)+'"'+(k+s.min==s.value?' selected':'')+'>'+esc(c)+'</option>').join('')+'</select>';
  else if(s.type=='onOff')input='<select id="v'+i+'"><option value="0"'+(s.value?'':' selected')+'>Off</option><option value="1"'+(s.value?' selected':'')+'>On</option></select>';
  else input='<input id="v'+i+'" type="number" step="'+(s.decimals?Math.pow(10,-s.decimals):s.step)+'" min="'+shown(s,s.min)+'" max="'+shown(s,s.max)+'" value="'+shown(s,s.value)+'"> '+esc(s.unit);
  h+='<div class="set"><div class="top"><label for="v'+i+'">'+esc(s.label)+'</label>'+input+'<button data-i="'+i+'">Save</button><span class="msg" id="m'+i+'"></span></div>'+
   '<div class="help">'+esc(s.help)+' <i>Now '+esc(s.text)+', default '+esc(s.defaultText)+'. Modbus holding register '+s.register+'.</i></div></div>';
 });
 $('sl').className='';$('sl').innerHTML=h;
 $('sl').querySelectorAll('button[data-i]').forEach(b=>b.onclick=()=>saveSetting(+b.dataset.i));
}
async function saveSetting(i){
 const s=meta[i],el=$('v'+i),m=$('m'+i);
 let raw=s.type=='number'?Math.round(parseFloat(el.value)*Math.pow(10,s.decimals)):parseInt(el.value);
 if(isNaN(raw)){m.textContent='Not a number';return;}
 if(s.confirm&&!confirm('Change '+s.label+'?  This changes what the inverter is told.'))return;
 try{const j=await(await fetch('/api/settings',{method:'POST',body:new URLSearchParams({[s.key]:raw})})).json();
  m.textContent=j.ok?'Saved':j.error;if(j.ok)setTimeout(loadSettings,600);}catch(e){m.textContent='Request failed';}
}
$('sets').addEventListener('toggle',e=>{if(e.target.open)loadSettings();});

// WiFi and firmware (AlphaRTU2TCP)
const ws=$('wst');
async function wifiLoad(){try{const j=await(await fetch('/api/wifi',{cache:'no-store'})).json();$('wn').value=j.deviceName;$('ws').value=j.ssid;
 ws.textContent=(j.connected?'Connected to '+j.ssid+' ('+j.ip+', '+j.rssi+' dBm)':'Not connected')+(j.builtIn?' - the built-in network':' - a saved network');}catch(e){}}
$('wifi').addEventListener('toggle',e=>{if(e.target.open)wifiLoad();});
$('scan').onclick=async()=>{ws.textContent='Looking for networks...';try{const l=await(await fetch('/api/wifi/scan')).json();
 const d=$('nets'),h=document.createElement('option');h.value='';h.textContent='Pick one of '+l.length+' to fill in Network';
 d.replaceChildren(h,...l.map(n=>{const o=document.createElement('option');o.value=n.ssid;o.textContent=n.ssid+'  ('+n.rssi+' dBm'+(n.open?', open':'')+')';o.dataset.open=n.open?1:'';return o;}));
 d.hidden=d.previousElementSibling.hidden=false;
 ws.textContent=l.length+' networks found - pick one from In range, or type a hidden one in Network';}catch(e){ws.textContent='Scan failed';}};
$('nets').onchange=e=>{const o=e.target.selectedOptions[0];if(!o.value)return;$('ws').value=o.value;$('wp').value='';if(!o.dataset.open)$('wp').focus();};
$('join').onclick=async()=>{const b=new URLSearchParams({deviceName:$('wn').value,ssid:$('ws').value});if($('wp').value!=='')b.set('password',$('wp').value);
 try{const j=await(await fetch('/api/wifi/connect',{method:'POST',body:b})).json();
 if(j.ok){ws.textContent='Trying '+j.ssid+' as '+j.deviceName+'...';follow(j.ssid,j.deviceName,Date.now());}else ws.textContent=j.error;}catch(e){ws.textContent='Request failed';}};
// Follow the attempt: the box is off this network while it tries, so a check that gets no answer just waits for the next.
let jt;function follow(ssid,name,t0){clearTimeout(jt);jt=setTimeout(async()=>{const s=Math.round((Date.now()-t0)/1000);
 try{const j=await(await fetch('/api/wifi',{cache:'no-store',signal:AbortSignal.timeout(3000)})).json();
  if(j.join=='joined'){ws.textContent='Joined '+ssid+' and saved - the box is at '+name+'.local ('+j.ip+')';return;}
  if(j.join=='failed'){ws.textContent="Couldn't join "+ssid+' (wrong password, or out of range?) - back on '+j.ssid+', nothing saved';$('wp').value='';return;}
  ws.textContent='Trying '+ssid+' as '+name+'... '+s+'s';}
 catch(e){ws.textContent='Trying '+ssid+'... '+s+'s (the box is off this network while it tries)';}
 if(s<90)follow(ssid,name,t0);else ws.textContent='No answer for 90s.  If it joined '+ssid+' it is at '+name+'.local on that network; if not, reload this page.';},2000);}
$('wclr').onclick=async()=>{if(!confirm('Forget the saved network and device name, and go back to the built-in network?'))return;
 try{const j=await(await fetch('/api/wifi/clear',{method:'POST'})).json();ws.textContent=j.ok?'Cleared - reconnecting to the built-in network':j.error;}catch(e){ws.textContent='Request failed';}};
$('up').onclick=async()=>{const f=$('fw').files[0],u=$('ust');if(!f)return;if(!confirm('Install '+f.name+'?  The box restarts.'))return;
 const d=new FormData();d.append('firmware',f,f.name);u.textContent='Uploading '+Math.round(f.size/1024)+' KB...';
 try{const j=await(await fetch('/api/update',{method:'POST',body:d})).json();u.textContent=j.ok?'Installed - restarting.  Reload in about 30 seconds.':'Failed: '+j.error;}catch(e){u.textContent='Upload failed';}};
}
</script></body></html>)HTML";

	bool authorised()
	{
		if (server.authenticate(WEB_USER, WEB_PASSWORD))
		{
			return true;
		}
		server.requestAuthentication(BASIC_AUTH, PRODUCT_NAME);
		return false;
	}

	void sendJson(const char* json, int code = 200)
	{
		server.sendHeader("Cache-Control", "no-store");
		server.send(code, "application/json", json);
	}

	// JSON string contents (quotes, backslashes, control characters escaped).
	String jsonText(const char* text)
	{
		String out;
		for (const char* p = text; *p; p++)
		{
			const char c = *p;
			if (c == '"' || c == '\\') { out += '\\'; out += c; }
			else if (static_cast<uint8_t>(c) < 0x20) { char u[8]; snprintf(u, sizeof(u), "\\u%04x", c); out += u; }
			else out += c;
		}
		return out;
	}

	long ageSeconds(uint32_t ms) { return ms == UINT32_MAX ? -1L : static_cast<long>(ms / 1000); }

	void handlePage()
	{
		if (!authorised()) return;
		server.send_P(200, "text/html", PAGE);
	}

	void handleScreen()
	{
		if (!authorised()) return;
		if (!display::present())
		{
			server.send(404, "text/plain", "no OLED");
			return;
		}
		const uint8_t* buffer = display::gfx().getBuffer();
		// A cheap fingerprint so the page only redraws when something changed.
		uint32_t hash = 2166136261u;
		for (size_t i = 0; i < 1024; i++)
		{
			hash = (hash ^ buffer[i]) * 16777619u;
		}
		char frame[12];
		snprintf(frame, sizeof(frame), "%08lx", static_cast<unsigned long>(hash));
		server.sendHeader("Cache-Control", "no-store");
		server.sendHeader("X-Awake", display::awake() ? "1" : "0");
		server.sendHeader("X-Frame", frame);
		server.send_P(200, "application/octet-stream", reinterpret_cast<const char*>(buffer), 1024);
	}

	void handleKey()
	{
		if (!authorised()) return;
		static const struct { const char* name; Key key; } KEYS[] = {
			{ "up", Key::up }, { "down", Key::down }, { "left", Key::left }, { "right", Key::right },
			{ "mid", Key::mid }, { "set", Key::set }, { "back", Key::back }, { "rst", Key::back },
		};
		const String k = server.arg("k");
		for (const auto& entry : KEYS)
		{
			if (k.equalsIgnoreCase(entry.name))
			{
				buttons::inject(entry.key);
				sendJson("{\"ok\":true}");
				return;
			}
		}
		sendJson("{\"ok\":false,\"error\":\"k must be up, down, left, right, mid, set or back\"}", 400);
	}

	void handleStatus()
	{
		if (!authorised()) return;
		const battery::Snapshot s = battery::snapshot();
		const AntBms::Status& st = s.status;
		const bool fresh = s.haveStatus && s.statusAgeMs <= static_cast<uint32_t>(settings::value(S_BMS_STALE_MS));
		const int32_t amps = settings::value(S_CURRENT_SIGN) ? st.currentDeciAmps : -st.currentDeciAmps;
		char json[2048];
		snprintf(json, sizeof(json),
				 "{\"firmware\":\"%s\",\"deviceName\":\"%s\",\"uptimeSeconds\":%llu,\"starts\":%lu,\"powerLosses\":%lu,\"brownouts\":%lu,"
				 "\"crashes\":%lu,\"freeHeap\":%lu,\"wifiRssi\":%d,\"ip\":\"%s\",\"modbusClients\":%u,\"testBattery\":%s,\"canPaused\":%s,"
				 "\"battery\":{\"valid\":%s,\"ageSeconds\":%ld,\"soc\":%u,\"volts\":%.1f,\"amps\":%.1f,\"watts\":%ld,"
				 "\"minCellMv\":%u,\"maxCellMv\":%u,\"cells\":%u,\"chargeMosfet\":\"%s\",\"dischargeMosfet\":\"%s\"},"
				 "\"can\":{\"inverter\":\"%s\",\"kbps\":%u,\"extendedIds\":%s,\"state\":\"%s\",\"lastSent\":%u,\"lastTotal\":%u,"
				 "\"lastCycleSeconds\":%.1f,\"inverterAgeSeconds\":%.1f,\"chargeAllowed\":%s,\"dischargeAllowed\":%s,"
				 "\"chargeWatts\":%u,\"dischargeWatts\":%u,\"cyclesOk\":%lu,\"cyclesFailed\":%lu,\"framesFailed\":%lu,"
				 "\"skippedStale\":%lu,\"reinitialisations\":%lu,\"received\":%lu,\"txErrors\":%u,\"rxErrors\":%u,\"taskMaxPassMs\":%lu},"
				 "\"bmsFrames\":{\"valid\":%lu,\"badChecksum\":%lu,\"badCellCount\":%lu,\"incomplete\":%lu,\"discardedBytes\":%lu}}",
				 FW_VERSION, jsonText(net::hostname()).c_str(), static_cast<unsigned long long>(uptimeMs() / 1000),
				 static_cast<unsigned long>(diag::starts()), static_cast<unsigned long>(diag::powerLosses()),
				 static_cast<unsigned long>(diag::brownouts()), static_cast<unsigned long>(diag::crashes()),
				 static_cast<unsigned long>(ESP.getFreeHeap()), WiFi.RSSI(), WiFi.localIP().toString().c_str(), modbustcp::clientCount(),
				 settings::value(S_TEST_BATTERY) ? "true" : "false", settings::value(S_PAUSE_CAN) ? "true" : "false",
				 fresh ? "true" : "false", ageSeconds(s.statusAgeMs), st.soc, st.totalVoltageDeciVolts / 10.0, amps / 10.0,
				 static_cast<long>(st.powerWatts), st.minCellMillivolts, st.maxCellMillivolts, st.cells,
				 AntBms::chargeMosfetStatusText(st.chargeMosfetStatus), AntBms::dischargeMosfetStatusText(st.dischargeMosfetStatus),
				 battery::inverterName(s.inverter), s.kbps, s.extendedIds ? "true" : "false", battery::txStateName(s.tx), s.lastSent,
				 s.lastTotal, s.lastCycleAgeMs == UINT32_MAX ? -1.0 : s.lastCycleAgeMs / 1000.0,
				 s.inverterAgeMs == UINT32_MAX ? -1.0 : s.inverterAgeMs / 1000.0, s.chargeAllowed ? "true" : "false",
				 s.dischargeAllowed ? "true" : "false", s.chargeWatts, s.dischargeWatts,
				 static_cast<unsigned long>(s.counters.canCyclesOk), static_cast<unsigned long>(s.counters.canCyclesFailed),
				 static_cast<unsigned long>(s.counters.canFramesFailed), static_cast<unsigned long>(s.counters.canCyclesSkippedStale),
				 static_cast<unsigned long>(s.counters.canReinitialisations), static_cast<unsigned long>(s.counters.inverterFrames),
				 s.tec, s.rec, static_cast<unsigned long>(s.taskLoopMaxMs), static_cast<unsigned long>(s.counters.bmsValidFrames),
				 static_cast<unsigned long>(s.counters.bmsBadChecksum), static_cast<unsigned long>(s.counters.bmsBadCellCount),
				 static_cast<unsigned long>(s.counters.bmsPartialFrames), static_cast<unsigned long>(s.bmsDiscardedBytes));
		sendJson(json);
	}

	void handleBms()
	{
		if (!authorised()) return;
		const battery::Snapshot s = battery::snapshot();
		if (!s.haveStatus)
		{
			sendJson("{\"valid\":false,\"error\":\"no BMS frame yet\"}");
			return;
		}
		const AntBms::Status& st = s.status;
		String json;
		json.reserve(1400);
		char part[512];
		snprintf(part, sizeof(part),
				 "{\"valid\":true,\"ageSeconds\":%.1f,\"testBattery\":%s,\"totalVoltage\":%.1f,\"antCurrent\":%.1f,"
				 "\"current\":%.1f,\"power\":%ld,\"soc\":%u,\"totalCapacityAh\":%.3f,\"remainingAh\":%.3f,\"cycledAh\":%.3f,"
				 "\"uptimeSeconds\":%lu,\"temperatures\":{\"mosfet\":%d,\"balancer\":%d,\"sensor1\":%d,\"sensor2\":%d,"
				 "\"sensor3\":%d,\"sensor4\":%d},",
				 s.statusAgeMs / 1000.0, s.testBattery ? "true" : "false", st.totalVoltageDeciVolts / 10.0, st.currentDeciAmps / 10.0,
				 (settings::value(S_CURRENT_SIGN) ? st.currentDeciAmps : -st.currentDeciAmps) / 10.0, static_cast<long>(st.powerWatts),
				 st.soc, st.totalCapacityMicroAmpHours / 1000000.0, st.capacityRemainingMicroAmpHours / 1000000.0,
				 st.cycleCapacityMilliAmpHours / 1000.0, static_cast<unsigned long>(st.uptimeSeconds), st.temperatures[0],
				 st.temperatures[1], st.temperatures[2], st.temperatures[3], st.temperatures[4], st.temperatures[5]);
		json += part;
		snprintf(part, sizeof(part),
				 "\"chargeMosfet\":{\"code\":%u,\"text\":\"%s\"},\"dischargeMosfet\":{\"code\":%u,\"text\":\"%s\"},"
				 "\"balancer\":{\"code\":%u,\"text\":\"%s\"},\"highestCell\":{\"number\":%u,\"volts\":%.3f},"
				 "\"lowestCell\":{\"number\":%u,\"volts\":%.3f},\"differenceVolts\":%.3f,\"averageCellVolts\":%.3f,\"cells\":[",
				 st.chargeMosfetStatus, AntBms::chargeMosfetStatusText(st.chargeMosfetStatus), st.dischargeMosfetStatus,
				 AntBms::dischargeMosfetStatusText(st.dischargeMosfetStatus), st.balancerStatus, AntBms::balancerStatusText(st.balancerStatus),
				 st.cellWithHighestVoltage, st.maxCellMillivolts / 1000.0, st.cellWithLowestVoltage, st.minCellMillivolts / 1000.0,
				 (st.maxCellMillivolts - st.minCellMillivolts) / 1000.0, st.averageCellMillivolts / 1000.0);
		json += part;
		for (uint8_t i = 0; i < st.cells; i++)
		{
			snprintf(part, sizeof(part), "%s%.3f", i ? "," : "", st.cellMillivolts[i] / 1000.0);
			json += part;
		}
		json += "]}";
		sendJson(json.c_str());
	}

	void frameJson(String& json, const CanFrame& f)
	{
		char part[96];
		snprintf(part, sizeof(part), "\"id\":\"0x%0*lX\",\"extended\":%s,\"data\":\"", f.extended ? 8 : 3,
				 static_cast<unsigned long>(f.id), f.extended ? "true" : "false");
		json += part;
		for (uint8_t b = 0; b < f.len && b < 8; b++)
		{
			snprintf(part, sizeof(part), "%s%02X", b ? " " : "", f.data[b]);
			json += part;
		}
		json += '"';
	}

	void handleCan()
	{
		if (!authorised()) return;
		const battery::Snapshot s = battery::snapshot();
		battery::FrameRecord tx[8];
		battery::RxSummary rx[24];
		const uint8_t txCount = battery::lastCycle(tx, 8);
		const uint8_t rxCount = battery::received(rx, 24);
		String json;
		json.reserve(3000);
		char part[160];
		snprintf(part, sizeof(part), "{\"inverter\":\"%s\",\"kbps\":%u,\"state\":\"%s\",\"lastCycleSeconds\":%.1f,\"sent\":[",
				 battery::inverterName(s.inverter), s.kbps, battery::txStateName(s.tx),
				 s.lastCycleAgeMs == UINT32_MAX ? -1.0 : s.lastCycleAgeMs / 1000.0);
		json += part;
		for (uint8_t i = 0; i < txCount; i++)
		{
			json += i ? ",{" : "{";
			frameJson(json, tx[i].frame);
			json += tx[i].ok ? ",\"ok\":true}" : ",\"ok\":false}";
		}
		json += "],\"received\":[";
		for (uint8_t i = 0; i < rxCount; i++)
		{
			json += i ? ",{" : "{";
			frameJson(json, rx[i].frame);
			snprintf(part, sizeof(part), ",\"count\":%lu,\"ageSeconds\":%.1f}", static_cast<unsigned long>(rx[i].count), rx[i].ageMs / 1000.0);
			json += part;
		}
		json += "]}";
		sendJson(json.c_str());
	}

	void handleSettingsGet()
	{
		const bool meta = server.hasArg("meta");
		server.sendHeader("Cache-Control", "no-store");
		server.setContentLength(CONTENT_LENGTH_UNKNOWN);
		server.send(200, "application/json", "");
		server.sendContent(meta ? "{\"settings\":[" : "{");
		for (uint8_t i = 0; i < SETTING_COUNT; i++)
		{
			const Setting s = static_cast<Setting>(i);
			const SettingInfo& in = settings::info(s);
			String part;
			if (!meta)
			{
				part = String(i ? "," : "") + "\"" + in.key + "\":" + String(settings::value(s));
				server.sendContent(part);
				continue;
			}
			char text[24], def[24];
			settings::format(s, settings::value(s), text, sizeof(text));
			settings::format(s, in.def, def, sizeof(def));
			static const char* const TYPES[] = { "number", "onOff", "choice" };
			part = String(i ? "," : "") + "{\"register\":" + String(i) + ",\"key\":\"" + in.key + "\",\"group\":\"" + settings::group(s) +
				   "\",\"label\":\"" + jsonText(in.label) + "\",\"help\":\"" + jsonText(in.help) + "\",\"type\":\"" +
				   TYPES[static_cast<uint8_t>(in.type)] + "\",\"value\":" + String(settings::value(s)) + ",\"text\":\"" + jsonText(text) +
				   "\",\"default\":" + String(in.def) + ",\"defaultText\":\"" + jsonText(def) + "\",\"min\":" + String(in.min) +
				   ",\"max\":" + String(in.max) + ",\"step\":" + String(in.step) + ",\"decimals\":" + String(in.decimals) +
				   ",\"unit\":\"" + jsonText(in.unit) + "\",\"confirm\":" + ((in.flags & SF_CONFIRM) ? "true" : "false") +
				   ",\"kept\":" + ((in.flags & SF_VOLATILE) ? "false" : "true") + ",\"restart\":" + ((in.flags & SF_RESTART) ? "true" : "false");
			if (in.type == SettingType::choice)
			{
				part += ",\"choices\":[";
				for (int32_t c = in.min; c <= in.max; c++) part += String(c > in.min ? "," : "") + "\"" + jsonText(in.choices[c]) + "\"";
				part += "]";
			}
			part += "}";
			server.sendContent(part);
		}
		server.sendContent(meta ? "]}" : "}");
		server.sendContent("");
	}

	void handleSettings()
	{
		if (!authorised()) return;
		if (server.method() != HTTP_POST)
		{
			handleSettingsGet();
			return;
		}
		if (server.hasArg("reset"))
		{
			const int i = settings::find(server.arg("reset").c_str());
			if (i < 0)
			{
				sendJson("{\"ok\":false,\"error\":\"reset: unknown setting\"}", 400);
				return;
			}
			settings::reset(static_cast<Setting>(i), "web");
			sendJson("{\"ok\":true}");
			return;
		}
		// Check every field before changing any
		int32_t values[SETTING_COUNT];
		bool given[SETTING_COUNT] = {};
		uint8_t count = 0;
		for (int a = 0; a < server.args(); a++)
		{
			const String name = server.argName(a);
			if (name == "plain") continue;
			const int i = settings::find(name.c_str());
			if (i < 0)
			{
				const String json = "{\"ok\":false,\"error\":\"unknown setting " + jsonText(name.c_str()) + " - see /api/settings\"}";
				sendJson(json.c_str(), 400);
				return;
			}
			const String v = server.arg(a);
			char* end = nullptr;
			const long value = strtol(v.c_str(), &end, 10);
			if (v.length() == 0 || *end != '\0' || !settings::valid(static_cast<Setting>(i), value))
			{
				const SettingInfo& in = settings::info(static_cast<Setting>(i));
				char error[160];
				snprintf(error, sizeof(error), "{\"ok\":false,\"error\":\"%s must be a whole number from %ld to %ld (raw units)\"}", in.key,
						 static_cast<long>(in.min), static_cast<long>(in.max));
				sendJson(error, 400);
				return;
			}
			values[i] = value;
			given[i] = true;
			count++;
		}
		for (uint8_t i = 0; i < SETTING_COUNT; i++)
		{
			if (given[i]) settings::set(static_cast<Setting>(i), values[i], "web");
		}
		char json[64];
		snprintf(json, sizeof(json), "{\"ok\":true,\"changed\":%u}", count);
		sendJson(json);
	}

	void handleResetCounters()
	{
		if (!authorised()) return;
		battery::resetCounters();
		LOGF("Counters reset from the web");
		sendJson("{\"ok\":true}");
	}

	// WiFi changes run from loop(), a moment after the reply has gone out.
	enum class WifiAction : uint8_t { none, join, forget };
	WifiAction wifiAction = WifiAction::none;
	uint32_t wifiActionAt = 0;
	char joinName[sizeof(Settings::deviceName)] = "";
	char joinNet[net::SSID_SIZE] = "";
	char joinPassword[net::PASSWORD_SIZE] = "";
	bool joinHasPassword = false;

	void handleWifi()
	{
		if (!authorised()) return;
		const char* states[] = { "none", "trying", "joined", "failed" };
		String json = "{\"deviceName\":\"" + jsonText(net::hostname()) + "\",\"ssid\":\"" + jsonText(net::ssid()) +
					  "\",\"builtIn\":" + (net::onBuiltIn() ? "true" : "false") + ",\"saved\":" + (net::hasSaved() ? "true" : "false") +
					  ",\"connected\":" + (net::wifiConnected() ? "true" : "false") + ",\"ip\":\"" + WiFi.localIP().toString() +
					  "\",\"rssi\":" + String(WiFi.RSSI()) + ",\"join\":\"" + states[static_cast<uint8_t>(net::joinState())] +
					  "\",\"joinSsid\":\"" + jsonText(net::joinSsid()) + "\"}";
		sendJson(json.c_str());
	}

	void handleWifiScan()
	{
		if (!authorised()) return;
		net::Network found[16];
		const uint8_t n = net::scan(found, 16);
		String json = "[";
		for (uint8_t i = 0; i < n; i++)
		{
			if (i) json += ',';
			json += "{\"ssid\":\"" + jsonText(found[i].ssid) + "\",\"rssi\":" + String(found[i].rssi) + ",\"open\":" + (found[i].open ? "true" : "false") + "}";
		}
		json += ']';
		sendJson(json.c_str());
	}

	void handleWifiConnect()
	{
		if (!authorised()) return;
		const String name = server.hasArg("deviceName") && server.arg("deviceName").length() ? server.arg("deviceName") : String(net::hostname());
		const String ssid = server.arg("ssid");
		if (!settings::validDeviceName(name.c_str()))
		{
			sendJson("{\"ok\":false,\"error\":\"deviceName: letters, digits and - only (1-31), not starting or ending with -\"}", 400);
			return;
		}
		if (ssid.length() == 0 || ssid.length() >= net::SSID_SIZE || server.arg("password").length() >= net::PASSWORD_SIZE)
		{
			sendJson("{\"ok\":false,\"error\":\"ssid (1-32 characters) is needed; password up to 64\"}", 400);
			return;
		}
		strlcpy(joinName, name.c_str(), sizeof(joinName));
		strlcpy(joinNet, ssid.c_str(), sizeof(joinNet));
		joinHasPassword = server.hasArg("password");
		strlcpy(joinPassword, joinHasPassword ? server.arg("password").c_str() : "", sizeof(joinPassword));
		wifiAction = WifiAction::join;
		wifiActionAt = millis() + 500;
		LOGF("Web: WiFi connect to %s as %s requested", joinNet, joinName);
		const String json = "{\"ok\":true,\"ssid\":\"" + jsonText(joinNet) + "\",\"deviceName\":\"" + jsonText(joinName) + "\"}";
		sendJson(json.c_str());
	}

	void handleWifiClear()
	{
		if (!authorised()) return;
		wifiAction = WifiAction::forget;
		wifiActionAt = millis() + 500;
		LOGF("Web: WiFi clear requested");
		sendJson("{\"ok\":true}");
	}

	// Firmware upload (multipart, field "firmware"), written straight to the other OTA slot.
	bool uploadAllowed = false;
	char uploadError[48] = "";

	void handleUpload()
	{
		HTTPUpload& up = server.upload();
		if (up.status == UPLOAD_FILE_START)
		{
			uploadError[0] = '\0';
			uploadAllowed = server.authenticate(WEB_USER, WEB_PASSWORD);
			if (!uploadAllowed)
			{
				strlcpy(uploadError, "not authorised", sizeof(uploadError));
				return;
			}
			LOGF("Web: firmware upload %s starting", up.filename.c_str());
			display::showOta("Web update", 0);
			if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH))
			{
				strlcpy(uploadError, Update.errorString(), sizeof(uploadError));
			}
		}
		else if (up.status == UPLOAD_FILE_WRITE)
		{
			if (!uploadAllowed || uploadError[0]) return;
			if (Update.write(up.buf, up.currentSize) != up.currentSize)
			{
				strlcpy(uploadError, Update.errorString(), sizeof(uploadError));
			}
			static uint32_t lastKb = 0;
			const uint32_t kb = up.totalSize / 1024;
			if (kb >= lastKb + 64 || kb < lastKb)
			{
				lastKb = kb;
				char status[24];
				snprintf(status, sizeof(status), "Received %lu KB", static_cast<unsigned long>(kb));
				display::showOta(status, -1);	// No bar: the size isn't known up front
				net::serviceOta();
			}
		}
		else if (up.status == UPLOAD_FILE_END)
		{
			if (!uploadAllowed || uploadError[0]) return;
			if (!Update.end(true))
			{
				strlcpy(uploadError, Update.errorString(), sizeof(uploadError));
			}
			else
			{
				LOGF("Web: firmware upload complete, %u bytes", static_cast<unsigned>(up.totalSize));
			}
		}
		else if (up.status == UPLOAD_FILE_ABORTED)
		{
			Update.abort();
			strlcpy(uploadError, "upload aborted", sizeof(uploadError));
		}
	}

	void handleUpdateDone()
	{
		if (!authorised()) return;
		if (uploadError[0] || !Update.isFinished())
		{
			LOGF("Web: firmware update failed: %s", uploadError[0] ? uploadError : "incomplete");
			display::showOta(uploadError[0] ? uploadError : "Update failed", -1);
			const String json = String("{\"ok\":false,\"error\":\"") + jsonText(uploadError[0] ? uploadError : "incomplete upload") + "\"}";
			sendJson(json.c_str(), 500);
			return;
		}
		display::showOta("Done - rebooting", 100);
		sendJson("{\"ok\":true,\"restarting\":true}");
		restartPending = true;
		restartAt = millis() + 800;
	}

	void handleRestart()
	{
		if (!authorised()) return;
		LOGF("Web: restart requested");
		sendJson("{\"ok\":true,\"restarting\":true}");
		restartPending = true;
		restartAt = millis() + 500;		// Let the reply go out first
	}
}

namespace webpanel
{
	void begin()
	{
		if (!ENABLE_WEB_PANEL)
		{
			return;
		}
		server.on("/", HTTP_GET, handlePage);
		server.on("/api/screen", HTTP_GET, handleScreen);
		server.on("/api/key", HTTP_POST, handleKey);
		server.on("/api/status", HTTP_GET, handleStatus);
		server.on("/api/bms", HTTP_GET, handleBms);
		server.on("/api/can", HTTP_GET, handleCan);
		server.on("/api/settings", HTTP_GET, handleSettings);
		server.on("/api/settings", HTTP_POST, handleSettings);
		server.on("/api/counters/reset", HTTP_POST, handleResetCounters);
		server.on("/api/restart", HTTP_POST, handleRestart);
		server.on("/api/wifi", HTTP_GET, handleWifi);
		server.on("/api/wifi/scan", HTTP_GET, handleWifiScan);
		server.on("/api/wifi/connect", HTTP_POST, handleWifiConnect);
		server.on("/api/wifi/clear", HTTP_POST, handleWifiClear);
		server.on("/api/update", HTTP_POST, handleUpdateDone, handleUpload);
		server.onNotFound([]() { server.send(404, "text/plain", "Not found"); });
		server.begin();
		started = true;
		LOGF("Web panel on port %u", WEB_PORT);
	}

	void loop()
	{
		if (!started)
		{
			return;
		}
		server.handleClient();
		if (wifiAction != WifiAction::none && static_cast<int32_t>(millis() - wifiActionAt) >= 0)
		{
			if (wifiAction == WifiAction::join) net::join(joinName, joinNet, joinHasPassword ? joinPassword : nullptr);
			else net::forget();
			wifiAction = WifiAction::none;
			joinPassword[0] = '\0';
		}
		if (restartPending && static_cast<int32_t>(millis() - restartAt) >= 0)
		{
			delay(100);
			ESP.restart();
		}
	}
}
