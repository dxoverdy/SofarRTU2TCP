#include "WebPanel.h"

#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>

#include "config.h"
#include "secrets.h"
#include "Bus.h"
#include "Buttons.h"
#include "Control.h"
#include "CtRelay.h"
#include "Display.h"
#include "Inverter.h"
#include "Log.h"
#include "ModbusTcp.h"
#include "Net.h"
#include "Settings.h"
#include "TimeZones.h"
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

	// The page: the screen drawn on a canvas from /api/screen, and the seven buttons.
	const char PAGE[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>SofarRTU2TCP</title>
<style>
:root{color-scheme:dark}
body{margin:0;min-height:100vh;display:flex;flex-direction:column;align-items:center;justify-content:center;
 background:#16181c;color:#cfd6df;font:15px system-ui,sans-serif;gap:18px}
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
.f input,.f select{background:#16181c;color:#e8edf3;border:1px solid #3a414c;border-radius:6px;padding:7px;font:inherit;min-width:0}
.acts{display:flex;gap:10px;flex-wrap:wrap;margin:8px 0}
.acts button{border-radius:8px;padding:8px 14px;font-size:14px}
.note{font-size:13px;color:#8b95a3;min-height:1.2em}
@media (prefers-reduced-motion:reduce){*{transition:none}}
</style></head><body>
<h1>SofarRTU2TCP</h1>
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
<details id="wifi"><summary>WiFi and device name</summary>
 <div class="f">
  <label for="wn">Device name</label><input id="wn" maxlength="31" autocomplete="off">
  <label for="ws">Network</label><input id="ws" maxlength="32" autocomplete="off">
  <label for="nets" hidden>In range</label><select id="nets" hidden></select>
  <label for="wp">Password</label><input id="wp" type="password" maxlength="64" placeholder="unchanged" autocomplete="new-password">
 </div>
 <div class="acts"><button id="scan">Find networks</button><button id="join">Connect</button><button id="wclr">Clear</button></div>
 <div class="note" id="wst"></div>
 <div class="note">Connect tries the new details and goes back to the current network if they don't work within 25 seconds.  Clear forgets the saved network and name and goes back to the network built in to the firmware.</div>
</details>
<details><summary>Firmware update</summary>
 <div class="acts"><input type="file" id="fw" accept=".bin"><button id="up">Install</button></div>
 <div class="note" id="ust">A firmware.bin built for this board (.pio/build/esp32/firmware.bin).  The box restarts when it's done.</div>
</details>
<script>
{
const c=document.getElementById('c'),x=c.getContext('2d'),img=x.createImageData(128,64),st=document.getElementById('st'),o=document.getElementById('o');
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
document.addEventListener('keydown',e=>{if(e.target.tagName=='INPUT')return;const k=keys[e.key];if(k){e.preventDefault();press(k);}});
poll();setInterval(poll,400);
const $=i=>document.getElementById(i),ws=$('wst');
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
		server.requestAuthentication(BASIC_AUTH, "SofarRTU2TCP");
		return false;
	}

	void sendJson(const char* json, int code = 200)
	{
		server.sendHeader("Cache-Control", "no-store");
		server.send(code, "application/json", json);
	}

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
		char json[1600];
		const uint64_t up = uptimeMs() / 1000;
		const bus::Stats& st = bus::stats();
		const inverter::Snapshot& snap = inverter::snapshot();
		const control::Status& cs = control::status();
		char why[24];
		control::reasonText(why, sizeof(why));
		char reply[64];
		control::replyText(reply, sizeof(reply));
		snprintf(json, sizeof(json),
				 "{\"firmware\":\"%s\",\"uptimeSeconds\":%llu,\"starts\":%lu,\"powerLosses\":%lu,\"brownouts\":%lu,\"crashes\":%lu,"
				 "\"freeHeap\":%lu,\"wifiRssi\":%d,\"ip\":\"%s\",\"inverterOnline\":%s,\"rs485Baud\":%lu,"
				 "\"rs485Paused\":%s,"
				 "\"modbusTcp\":\"%s\",\"modbusTcpClients\":%u,\"busTransactions\":%lu,\"busCacheHits\":%lu,\"busFailures\":%lu,"
				 "\"ctRelay\":%s,"
				 "\"inverter\":{\"model\":\"%s\",\"valid\":%s,\"runState\":%u,\"runStateName\":\"%s\",\"rawState\":%u,"
				 "\"stateText\":\"%s\",\"fault\":%s,\"socPercent\":%u,"
				 "\"batteryWatts\":%ld,\"gridWatts\":%ld,\"loadWatts\":%ld,\"solarWatts\":%ld,\"gridVolts\":%.1f,"
				 "\"batteryVolts\":%.2f,\"batteryTemp\":%d,\"inverterTemp\":%d,\"countdownSeconds\":%u,"
				 "\"importTodayKwh\":%.2f,\"exportTodayKwh\":%.2f},"
				 "\"control\":{\"enabled\":%s,\"action\":\"%s\",\"watts\":%u,\"reason\":\"%s\",\"held\":%s,"
				 "\"override\":\"%s\",\"clockSet\":%s,\"lastReply\":\"%s\",\"statusWord\":%u,\"commands\":%lu,"
				 "\"refused\":%lu,\"heartbeats\":%lu,\"heartbeatFailures\":%lu}}",
				 FW_VERSION, static_cast<unsigned long long>(up), static_cast<unsigned long>(diag::starts()),
				 static_cast<unsigned long>(diag::powerLosses()), static_cast<unsigned long>(diag::brownouts()),
				 static_cast<unsigned long>(diag::crashes()), static_cast<unsigned long>(ESP.getFreeHeap()), WiFi.RSSI(),
				 WiFi.localIP().toString().c_str(), inverter::online() ? "true" : "false",
				 static_cast<unsigned long>(bus::baudRate()), bus::paused() ? "true" : "false",
				 modbustcp::stateName(), modbustcp::clientCount(), static_cast<unsigned long>(st.transactions),
				 static_cast<unsigned long>(st.cacheHits), static_cast<unsigned long>(st.failures),
				 ctrelay::on() ? "true" : "false",
				 inverter::modelName(inverter::currentModel()), snap.valid ? "true" : "false", snap.runState,
				 inverter::runStateName(snap.runState), snap.rawState, inverter::stateText(snap), snap.fault ? "true" : "false",
				 snap.socPercent, static_cast<long>(snap.batteryWatts), static_cast<long>(snap.gridWatts),
				 static_cast<long>(snap.loadWatts), static_cast<long>(snap.solarWatts), snap.gridDeciVolts / 10.0,
				 snap.batteryCentiVolts / 100.0, snap.batteryTemp, snap.inverterTemp, snap.countdownSeconds,
				 snap.importTodayCentiKwh / 100.0, snap.exportTodayCentiKwh / 100.0,
				 control::enabled() ? "true" : "false", control::actionName(cs.action), cs.watts, why,
				 cs.held ? "true" : "false", control::overrideAction() == control::Action::none ? "schedule" : control::actionName(control::overrideAction()),
				 control::clockValid() ? "true" : "false", reply, cs.statusWord, static_cast<unsigned long>(cs.commands),
				 static_cast<unsigned long>(cs.refused), static_cast<unsigned long>(cs.heartbeats),
				 static_cast<unsigned long>(cs.heartbeatFailures));
		sendJson(json);
	}

	void settingsJson(char* json, size_t size)
	{
		const Settings& s = settings::get();
		snprintf(json, size,
				 "{\"model\":%u,\"modelName\":\"%s\",\"modbusTcpWrites\":%s,\"timeZone\":\"%s\",\"relayFitted\":%s,"
				 "\"screenTimeoutSeconds\":%u,\"ctRelay\":%s,\"relayStandby\":%s,\"control\":%s,\"maxSoc\":%u,\"minSoc\":%u,"
				 "\"floorAction\":\"%s\"}",
				 s.model, inverter::modelName(s.model), s.modbusTcpWrites ? "true" : "false", s.timeZone, s.relayFitted ? "true" : "false", s.screenTimeoutSeconds, s.ctRelay ? "true" : "false",
				 s.relayStandby ? "true" : "false", s.control ? "true" : "false", s.maxSoc, s.minSoc,
				 s.floorAction ? "auto" : "standby");
	}

	bool argBool(const String& v)
	{
		return v == "1" || v.equalsIgnoreCase("true") || v.equalsIgnoreCase("on") || v.equalsIgnoreCase("yes");
	}

	void handleSettings()
	{
		if (!authorised()) return;
		char json[900];
		if (server.method() != HTTP_POST)
		{
			settingsJson(json, sizeof(json));
			sendJson(json);
			return;
		}

		Settings& s = settings::get();
		String changed;
		auto num = [&](const char* name, auto& field) {
			if (server.hasArg(name)) { field = static_cast<std::remove_reference_t<decltype(field)>>(server.arg(name).toInt()); changed += name; changed += ' '; }
		};
		auto flag = [&](const char* name, bool& field) {
			if (server.hasArg(name)) { field = argBool(server.arg(name)); changed += name; changed += ' '; }
		};
		flag("relayFitted", s.relayFitted);
		flag("modbusTcpWrites", s.modbusTcpWrites);
		num("model", s.model);		// 0 ME3000SP, 1 HYD-ES, 2 HYD EP/KTL (validated: anything else is 0)
		bool zoneChanged = false;
		if (server.hasArg("timeZone"))
		{
			const String z = server.arg("timeZone");
			if (timezones::find(z.c_str()) < 0)
			{
				sendJson("{\"ok\":false,\"error\":\"unknown timeZone - see /api/timezones\"}", 400);
				return;
			}
			zoneChanged = strcmp(z.c_str(), s.timeZone) != 0;
			strncpy(s.timeZone, z.c_str(), sizeof(s.timeZone) - 1);
			s.timeZone[sizeof(s.timeZone) - 1] = '\0';
			changed += "timeZone ";
		}
		num("screenTimeoutSeconds", s.screenTimeoutSeconds);
		const bool relayBefore = s.ctRelay;
		flag("ctRelay", s.ctRelay);
		flag("relayStandby", s.relayStandby);
		flag("control", s.control);
		num("maxSoc", s.maxSoc);
		num("minSoc", s.minSoc);
		if (server.hasArg("floorAction"))
		{
			s.floorAction = server.arg("floorAction").equalsIgnoreCase("auto") || server.arg("floorAction") == "1" ? 1 : 0;
			changed += "floorAction ";
		}
		settings::save();		// Validates (clamps) as well
		control::scheduleChanged();
		if (zoneChanged) configTzTime(timezones::posixFor(s.timeZone), CLOCK_NTP_SERVER_1, CLOCK_NTP_SERVER_2);
		if (s.ctRelay != relayBefore || server.hasArg("relayFitted")) ctrelay::apply();
		LOGF("Web: settings changed: %s", changed.length() ? changed.c_str() : "(nothing)");
		settingsJson(json, sizeof(json));
		sendJson(json);
	}

	// GET: what battery control is doing.  POST do=schedule|auto|charge|discharge|standby|save
	// [&watts=N]: the manual override, as the panel's Battery > Now.  POST relay=1/0: the CT relay.
	void handleBattery()
	{
		if (!authorised()) return;
		if (server.method() == HTTP_POST)
		{
			if (server.hasArg("relay") && !settings::get().relayFitted)
			{
				sendJson("{\"ok\":false,\"error\":\"no relay on this box (relayFitted)\"}", 409);
				return;
			}
			if (server.hasArg("relay"))
			{
				settings::get().ctRelay = argBool(server.arg("relay"));
				settings::save();
				ctrelay::apply();
				LOGF("Web: CT relay %s", settings::get().ctRelay ? "high (CT cut)" : "low (CT on)");
			}
			if (server.hasArg("do"))
			{
				static const char* const NAMES[] = { "schedule", "auto", "charge", "discharge", "standby", "save" };	// control::Action
				const String d = server.arg("do");
				int found = -1;
				for (int i = 0; i < 6; i++) if (d.equalsIgnoreCase(NAMES[i])) found = i;
				if (found < 0)
				{
					sendJson("{\"ok\":false,\"error\":\"do must be schedule, auto, charge, discharge, standby or save\"}", 400);
					return;
				}
				if (!control::enabled())
				{
					sendJson("{\"ok\":false,\"error\":\"battery control is off (Battery > Control, or POST /api/settings control=1)\"}", 409);
					return;
				}
				const long w = server.hasArg("watts") ? server.arg("watts").toInt() : control::overrideWatts();
				control::setOverride(static_cast<control::Action>(found), static_cast<uint16_t>(w < 0 ? 0 : w > settings::maxWatts() ? settings::maxWatts() : w));
				LOGF("Web: battery %s", NAMES[found]);
			}
		}
		const control::Status& cs = control::status();
		char why[24];
		control::reasonText(why, sizeof(why));
		char reply[64], json[400];
		control::replyText(reply, sizeof(reply));
		snprintf(json, sizeof(json),
				 "{\"ok\":true,\"control\":%s,\"override\":\"%s\",\"overrideWatts\":%u,\"action\":\"%s\",\"watts\":%u,"
				 "\"reason\":\"%s\",\"held\":%s,\"guard\":\"%s\",\"relay\":%s,\"lastReply\":\"%s\"}",
				 control::enabled() ? "true" : "false",
				 control::overrideAction() == control::Action::none ? "schedule" : control::actionName(control::overrideAction()),
				 control::overrideWatts(), control::actionName(cs.action), cs.watts, why,
				 cs.held ? "true" : "false", control::guardName(control::guard()), ctrelay::on() ? "true" : "false", reply);
		sendJson(json);
	}

	void handleTimeZones()
	{
		if (!authorised()) return;
		String json = "[";
		for (size_t i = 0; i < timezones::count(); i++)
		{
			if (i) json += ',';
			json += '"';
			json += timezones::name(i);
			json += '"';
		}
		json += ']';
		sendJson(json.c_str());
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
		server.on("/api/settings", HTTP_GET, handleSettings);
		server.on("/api/settings", HTTP_POST, handleSettings);
		server.on("/api/restart", HTTP_POST, handleRestart);
		server.on("/api/timezones", HTTP_GET, handleTimeZones);
		server.on("/api/battery", HTTP_GET, handleBattery);
		server.on("/api/battery", HTTP_POST, handleBattery);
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
