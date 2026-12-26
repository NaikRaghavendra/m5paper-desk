#include "web_portal.h"
#include "net_sync.h"

#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include <Update.h>
#include <WiFi.h>
#include <esp_random.h>

static constexpr size_t MAX_UPLOAD_S6_BYTES = 140000;

// Clean, modern, responsive single-page Configuration Website stored in Flash PROGMEM
static const char PORTAL_HTML[] PROGMEM = R"rawliteral(
<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>M5Paper Color Desk</title>
<style>
:root{--bg:#f5f6f8;--card:#ffffff;--ink:#111827;--muted:#6b7280;--accent:#1d4ed8;--danger:#dc2626;--ok:#15803d;--line:#e5e7eb}
*{box-sizing:border-box}
body{margin:0;font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif;background:var(--bg);color:var(--ink);line-height:1.45}
header{background:#0f172a;color:#fff;padding:16px 20px;display:flex;justify-content:space-between;align-items:center;flex-wrap:wrap;gap:10px}
header h1{margin:0;font-size:18px;font-weight:700;letter-spacing:.2px}
.pill{font-size:12px;background:#1e293b;padding:5px 10px;border-radius:99px;color:#cbd5e1}
main{max-width:920px;margin:20px auto;padding:0 14px 60px}
.tabs{display:flex;gap:8px;flex-wrap:wrap;margin-bottom:16px}
.tab{border:1px solid var(--line);background:var(--card);color:var(--ink);padding:8px 14px;border-radius:10px;cursor:pointer;font-weight:600;font-size:13px}
.tab.active{background:var(--accent);color:#fff;border-color:var(--accent)}
.card{background:var(--card);border:1px solid var(--line);border-radius:14px;padding:18px;margin-bottom:16px;box-shadow:0 1px 2px rgba(0,0,0,.04)}
.card h2{margin:0 0 12px;font-size:15px;font-weight:700}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(220px,1fr));gap:12px}
label{display:block;font-size:12px;font-weight:600;color:var(--muted);margin-bottom:4px}
input,select{width:100%;padding:9px 11px;border:1px solid #cbd5e1;border-radius:8px;font-size:14px;background:#fff}
button{background:var(--accent);color:#fff;border:0;padding:9px 15px;border-radius:9px;font-weight:600;font-size:13px;cursor:pointer}
button.sec{background:#e2e8f0;color:#111827}
button.danger{background:var(--danger)}
button.ok{background:var(--ok)}
.row{display:flex;gap:8px;align-items:center;flex-wrap:wrap}
.list-item{display:flex;justify-content:space-between;align-items:center;padding:8px 10px;border:1px solid var(--line);border-radius:9px;margin-bottom:8px;gap:8px}
.hidden{display:none!important}
.toast{position:fixed;bottom:18px;right:18px;background:#0f172a;color:#fff;padding:10px 16px;border-radius:10px;font-size:13px;display:none;z-index:99}
canvas{max-width:100%;border:1px solid #111;border-radius:8px;background:#fff}
.small{font-size:12px;color:var(--muted)}
</style>
</head>
<body>
<header>
  <h1>M5Paper Color Desk</h1>
  <div class="row">
    <span class="pill" id="statPill">Loading...</span>
    <button class="sec" onclick="exitPortal()">Exit &amp; Display</button>
  </div>
</header>
<main>
  <!-- PIN Lock Card -->
  <div class="card hidden" id="authCard">
    <h2>Unlock Device Configuration</h2>
    <p class="small">Enter your Admin PIN to modify Wi-Fi, cities, news, radio, or upload photos.</p>
    <div class="row">
      <input id="loginPin" type="password" placeholder="Admin PIN" style="max-width:220px">
      <button onclick="doLogin()">Unlock</button>
    </div>
  </div>

  <div id="appBody">
    <div class="tabs">
      <button class="tab active" onclick="showTab('wifi',this)">Wi-Fi &amp; Security</button>
      <button class="tab" onclick="showTab('display',this)">Display &amp; Cities</button>
      <button class="tab" onclick="showTab('media',this)">News &amp; Radio</button>
      <button class="tab" onclick="showTab('photos',this)">Photo Frame</button>
      <button class="tab" onclick="showTab('system',this)">System &amp; OTA</button>
    </div>

    <!-- TAB 1: Wi-Fi & Security -->
    <section id="tab-wifi">
      <div class="card">
        <h2>Wi-Fi Self-Service Setup</h2>
        <div class="row" style="margin-bottom:10px">
          <button class="sec" onclick="scanWifi()">Scan 2.4 GHz Networks</button>
          <span class="small" id="scanMsg"></span>
        </div>
        <div id="scanList" style="margin-bottom:12px"></div>
        <div class="grid">
          <div><label>Wi-Fi SSID</label><input id="wifiSsid" placeholder="Home Wi-Fi name"></div>
          <div><label>Wi-Fi Password</label><input id="wifiPass" type="password" placeholder="WPA2 password"></div>
          <div><label>Device Admin PIN (4-16 chars, optional update)</label><input id="newPin" type="password" placeholder="e.g. 2468"></div>
        </div>
        <div class="row" style="margin-top:14px">
          <button class="ok" onclick="saveWifi()">Save Wi-Fi &amp; Security</button>
          <button class="sec" onclick="syncBrowserTime()">Set RTC from Browser Clock (Offline)</button>
        </div>
      </div>
    </section>

    <!-- TAB 2: Display, Longevity & 2-City Selector -->
    <section id="tab-display" class="hidden">
      <div class="card">
        <h2>Active Cities (Pick Any 2 to Display)</h2>
        <div class="grid">
          <div><label>City Slot 1 (Left / Primary)</label><select id="city1Sel"></select></div>
          <div><label>City Slot 2 (Right / Secondary)</label><select id="city2Sel"></select></div>
        </div>
        <h2 style="margin-top:18px">Saved Cities Library</h2>
        <div id="citiesList"></div>
        <div class="grid" style="margin-top:12px">
          <div><label>Quick-Add Common Indian &amp; Global Cities</label>
            <select id="cityPresetSel" onchange="pickPresetCity(this.value)">
              <option value="">-- Select a city to add --</option>
            </select>
          </div>
          <div><label>Search Any City (Type to search)</label>
            <input id="citySearch" placeholder="Type city name (e.g. Udupi, Udaipur, Zurich)..." oninput="onCitySearch()">
            <div id="citySearchRes" style="margin-top:4px"></div>
          </div>
        </div>
        <div class="grid" style="margin-top:10px">
          <div><label>City Name</label><input id="addCityName" placeholder="e.g. Hamburg"></div>
          <div><label>Country</label><input id="addCityCC" placeholder="DE / IN / CH"></div>
          <div><label>Latitude</label><input id="addCityLat" type="number" step="0.0001" placeholder="53.5511"></div>
          <div><label>Longitude</label><input id="addCityLon" type="number" step="0.0001" placeholder="9.9937"></div>
          <div><label>UTC Offset (min, e.g. 330 IST, 60 CET)</label><input id="addCityUtc" type="number" step="15" value="60"></div>
        </div>
        <div class="row" style="margin-top:10px">
          <button class="sec" onclick="addCity()">+ Add City</button>
          <span class="small">City Slot 1 (Primary) also sets your Panchangam sunrise/sunset location.</span>
        </div>
      </div>

      <div class="card">
        <h2>Clock, Longevity &amp; SHT40 Calibration</h2>
        <div class="grid">
          <div><label>Time Format</label>
            <select id="use24h"><option value="1">24-Hour</option><option value="0">12-Hour AM/PM</option></select>
          </div>
          <div><label>Dashboard Bottom Widget</label>
            <select id="dashFooter"><option value="0">German Word + Gita Verse</option><option value="1">German Word + Panchangam Details</option><option value="2">German Word + Top News</option></select>
          </div>
          <div><label>Timezone (POSIX TZ)</label>
            <select id="tzPreset" onchange="document.getElementById('tzPosix').value=this.value">
              <option value="IST-5:30">India (IST, UTC+5:30)</option>
              <option value="CET-1CEST,M3.5.0,M10.5.0/3">Germany / Switzerland (CET/CEST)</option>
              <option value="UTC0">UTC</option>
              <option value="PST8PDT,M3.2.0,M11.1.0">US Pacific</option>
              <option value="EST5EDT,M3.2.0,M11.1.0">US Eastern</option>
            </select>
          </div>
          <div><label>Custom POSIX TZ</label><input id="tzPosix"></div>
          <div><label>TZ Short Label</label><input id="tzLabel" placeholder="IST / CET"></div>
          <div><label>Display Refresh (min, >=30; Trends log every 30m)</label><input id="refMin" type="number" min="30" max="180"></div>
          <div><label>Wi-Fi Sync Every (hours)</label><input id="syncHr" type="number" min="1" max="24"></div>
          <div><label>Quiet Hours Start (0-23)</label><input id="qStart" type="number" min="0" max="23"></div>
          <div><label>Quiet Hours End (0-23)</label><input id="qEnd" type="number" min="0" max="23"></div>
          <div><label>SHT40 Temp Offset (°C)</label><input id="shtOff" type="number" step="0.1" min="-10" max="10"></div>
          <div><label>Gemini API Key (Optional — Pollinations works without a key; NVS: <span id="geminiKeyHint" class="muted">checking...</span>)</label>
            <div class="row"><input id="geminiKey" type="password" autocomplete="off" placeholder="AIza... (optional: enhances prompt &amp; fallback)" style="flex:1"><button type="button" class="sec" onclick="clearGeminiKey()">Clear</button></div>
          </div>
          <div><label>Options</label>
            <div class="row" style="padding-top:6px">
              <label><input type="checkbox" id="qEnabled" style="width:auto"> Quiet Hours</label>
              <label><input type="checkbox" id="deepSleep" style="width:auto"> Battery Deep Sleep</label>
              <label><input type="checkbox" id="sndFb" style="width:auto"> Button Ticks</label>
              <label><input type="checkbox" id="artAutoGen" style="width:auto"> Daily Art on Visit</label>
            </div>
          </div>
        </div>
        <div class="row" style="margin-top:14px">
          <button class="ok" onclick="saveAllConfig()">Save Display &amp; Cities</button>
        </div>
      </div>
    </section>

    <!-- TAB 3: News & Radio -->
    <section id="tab-media" class="hidden">
      <div class="card">
        <h2>News RSS Feeds (India &amp; Germany Defaults)</h2>
        <div id="newsList"></div>
        <div class="grid" style="margin-top:10px">
          <div><label>Source Name</label><input id="addNewsName" placeholder="e.g. NDTV"></div>
          <div><label>Region Tag</label><input id="addNewsReg" placeholder="IN / DE / WORLD"></div>
          <div><label>RSS Feed URL</label><input id="addNewsUrl" placeholder="https://..."></div>
        </div>
        <div class="row" style="margin-top:10px">
          <button class="sec" onclick="addNews()">+ Add RSS Feed</button>
        </div>
      </div>

      <div class="card">
        <h2>Internet Radio Stations (MP3 Streams — Add &amp; Reorder)</h2>
        <div id="radioList"></div>
        <div class="grid" style="margin-top:10px">
          <div><label>Station Name</label><input id="addRadioName" placeholder="e.g. Energy Basel"></div>
          <div><label>Region</label><input id="addRadioReg" placeholder="DE / CH / IN"></div>
          <div><label>MP3 Stream URL (HTTP)</label><input id="addRadioUrl" placeholder="http://.../stream.mp3"></div>
        </div>
        <div class="row" style="margin-top:10px">
          <button class="sec" onclick="addRadio()">+ Add Station</button>
          <button class="ok" onclick="saveAllConfig()">Save News &amp; Radio</button>
        </div>
      </div>
    </section>

    <!-- TAB 4: Spectra 6 Photo Frame -->
    <section id="tab-photos" class="hidden">
      <div class="card">
        <h2>Spectra 6 Photo Studio (Wi-Fi Upload)</h2>
        <p class="small">Select any photo. It is automatically cropped to 600x400 and Floyd-Steinberg dithered to the exact 6-color Spectra 6 palette in your browser before uploading.</p>
        <div class="row" style="margin-bottom:12px">
          <input type="file" id="photoFile" accept="image/*" style="max-width:300px" onchange="processPhoto()">
          <input id="photoName" placeholder="filename.s6" style="max-width:180px">
          <button class="ok" onclick="uploadPhoto()">Upload to Device</button>
        </div>
        <canvas id="previewCanvas" width="600" height="400"></canvas>
      </div>
      <div class="card">
        <h2>Stored Photos (Flash &amp; SD)</h2>
        <div id="photosList"></div>
      </div>
    </section>

    <!-- TAB 5: System & OTA -->
    <section id="tab-system" class="hidden">
      <div class="card">
        <h2>Device Health &amp; Display Longevity</h2>
        <div id="sysInfo" class="small">Loading telemetry...</div>
      </div>
      <div class="card">
        <h2>Firmware OTA Update</h2>
        <p class="small">Upload a compiled <code>firmware.bin</code> to update wirelessly.</p>
        <div class="row">
          <input type="file" id="otaFile" accept=".bin" style="max-width:320px">
          <button class="danger" onclick="uploadOta()">Flash Firmware OTA</button>
        </div>
      </div>
    </section>
  </div>
</main>
<div class="toast" id="toast"></div>

<script>
const S6 = [[0,0,0],[255,255,255],[255,225,0],[210,25,25],[20,65,210],[25,145,55]];
let token = localStorage.getItem('m5tok') || '';
let cfg = null;
let lastS6Bytes = null;

function toast(m){const t=document.getElementById('toast');t.textContent=m;t.style.display='block';setTimeout(()=>t.style.display='none',3000);}
function hdrs(){return token?{'X-Auth-Token':token}:{};}
async function api(url,opt={}){opt.headers=Object.assign(hdrs(),opt.headers||{});const r=await fetch(url,opt);if(r.status===401){showAuth(true);throw new Error('Unauthorized');}return r;}

function showAuth(locked){
  document.getElementById('authCard').classList.toggle('hidden',!locked);
  document.getElementById('appBody').classList.toggle('hidden',locked);
}
function showTab(name,btn){
  document.querySelectorAll('section').forEach(s=>s.classList.add('hidden'));
  document.getElementById('tab-'+name).classList.remove('hidden');
  document.querySelectorAll('.tab').forEach(b=>b.classList.remove('active'));
  btn.classList.add('active');
  if(name==='photos') loadPhotos();
}

async function doLogin(){
  const pin=document.getElementById('loginPin').value;
  const r=await fetch('/api/login',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({pin})});
  if(!r.ok){toast('Incorrect PIN');return;}
  const j=await r.json();
  token=j.token||'';localStorage.setItem('m5tok',token);
  showAuth(false);initLoad();toast('Unlocked');
}

async function initLoad(){
  try{
    const sr=await fetch('/api/status');const st=await sr.json();
    document.getElementById('statPill').textContent =
      `Bat ${st.battery_pct}% | Desk ${st.sht_valid?st.sht_temp.toFixed(1)+'°C':'--'} | Refreshes ${st.total_refreshes}`;
    document.getElementById('sysInfo').innerHTML =
      `<b>Wi-Fi:</b> ${st.wifi_connected?'Connected':'AP / Offline'} (${st.ip})<br>`+
      `<b>Battery:</b> ${st.battery_pct}% (${st.battery_mv} mV, USB: ${st.usb?'Yes':'No'})<br>`+
      `<b>Onboard SHT40:</b> ${st.sht_valid?st.sht_temp.toFixed(1)+'°C, '+st.sht_hum.toFixed(0)+'% RH':'N/A'}<br>`+
      `<b>SD Card:</b> ${st.sd?'Mounted':'Not inserted (Using 16MB Internal Flash)'}<br>`+
      `<b>Display Refreshes:</b> ${st.daily_refreshes} today / ${st.total_refreshes} lifetime`;
    if(st.pin_required && !token){showAuth(true);return;}
    try{const gsr=await api('/api/gemini/status');const gs=await gsr.json();document.getElementById('geminiKeyHint').textContent=gs.hint||'Not set';}catch(e){}
    const cr=await api('/api/config');cfg=await cr.json();
    renderConfigForm();
  }catch(e){}
}

function renderConfigForm(){
  if(!cfg)return;
  document.getElementById('use24h').value=cfg.use_24h?1:0;
  document.getElementById('dashFooter').value=cfg.dash_footer;
  document.getElementById('tzPosix').value=cfg.tz_posix;
  document.getElementById('tzLabel').value=cfg.tz_label;
  document.getElementById('refMin').value=cfg.refresh_interval_min;
  document.getElementById('syncHr').value=cfg.sync_interval_hours;
  document.getElementById('qStart').value=cfg.quiet_start_hour;
  document.getElementById('qEnd').value=cfg.quiet_end_hour;
  document.getElementById('shtOff').value=cfg.sht_temp_offset_c;
  document.getElementById('qEnabled').checked=!!cfg.quiet_hours_enabled;
  document.getElementById('deepSleep').checked=!!cfg.deep_sleep_on_battery;
  document.getElementById('sndFb').checked=!!cfg.sound_feedback;
  document.getElementById('artAutoGen').checked=(cfg.daily_art_auto_gen!==false);

  initCityPresets();

  // Cities dropdowns & reorderable list
  const s1=document.getElementById('city1Sel'), s2=document.getElementById('city2Sel'), cl=document.getElementById('citiesList');
  s1.innerHTML=''; s2.innerHTML=''; cl.innerHTML='';
  cfg.cities.forEach((c,i)=>{
    const lbl=`${c.name} (${c.country})`;
    s1.add(new Option(lbl,i,false,i===cfg.active_city_1));
    s2.add(new Option(lbl,i,false,i===cfg.active_city_2));
    cl.innerHTML+=`<div class="list-item"><span><b>${c.name}</b> (${c.country}) — ${c.lat.toFixed(2)}, ${c.lon.toFixed(2)} (UTC${c.utc_offset_min>=0?'+':''}${(c.utc_offset_min/60).toFixed(1)})</span><div class="row"><button class="sec" onclick="moveItem('cities',${i},-1)" ${i===0?'disabled':''}>▲</button><button class="sec" onclick="moveItem('cities',${i},1)" ${i===cfg.cities.length-1?'disabled':''}>▼</button><button class="danger" onclick="delCity(${i})">✕</button></div></div>`;
  });

  // News reorderable list
  const nl=document.getElementById('newsList'); nl.innerHTML='';
  cfg.news_sources.forEach((n,i)=>{
    nl.innerHTML+=`<div class="list-item"><span><b>[${n.region}] ${n.name}</b><br><span class="small">${n.url}</span></span><div class="row"><button class="sec" onclick="moveItem('news_sources',${i},-1)" ${i===0?'disabled':''}>▲</button><button class="sec" onclick="moveItem('news_sources',${i},1)" ${i===cfg.news_sources.length-1?'disabled':''}>▼</button><button class="danger" onclick="delNews(${i})">✕</button></div></div>`;
  });

  // Radio MP3 reorderable list
  const rl=document.getElementById('radioList'); rl.innerHTML='';
  cfg.radio_stations.forEach((r,i)=>{
    rl.innerHTML+=`<div class="list-item"><span><b>${i+1}. [${r.region}] ${r.name}</b><br><span class="small">${r.url}</span></span><div class="row"><button class="sec" onclick="moveItem('radio_stations',${i},-1)" ${i===0?'disabled':''}>▲</button><button class="sec" onclick="moveItem('radio_stations',${i},1)" ${i===cfg.radio_stations.length-1?'disabled':''}>▼</button><button class="danger" onclick="delRadio(${i})">✕</button></div></div>`;
  });
}

function moveItem(key, idx, dir){
  const arr = cfg[key];
  const tgt = idx + dir;
  if(!arr || tgt < 0 || tgt >= arr.length) return;
  [arr[idx], arr[tgt]] = [arr[tgt], arr[idx]];
  if(key === 'radio_stations'){
    if(cfg.active_radio_idx === idx) cfg.active_radio_idx = tgt;
    else if(cfg.active_radio_idx === tgt) cfg.active_radio_idx = idx;
  }
  renderConfigForm();
  toast('Reordered — click Save to apply');
}

const CITY_PRESETS = [
  ['Bengaluru','IN',12.9716,77.5946,330],['Mumbai','IN',19.0760,72.8777,330],
  ['New Delhi','IN',28.6139,77.2090,330],['Pune','IN',18.5204,73.8567,330],
  ['Hyderabad','IN',17.3850,78.4867,330],['Chennai','IN',13.0827,80.2707,330],
  ['Kolkata','IN',22.5726,88.3639,330],['Ahmedabad','IN',23.0225,72.5714,330],
  ['Jaipur','IN',26.9124,75.7873,330],['Kochi','IN',9.9312,76.2673,330],
  ['Lucknow','IN',26.8467,80.9462,330],['Chandigarh','IN',30.7333,76.7794,330],
  ['Surat','IN',21.1702,72.8311,330],['Nagpur','IN',21.1458,79.0882,330],
  ['Indore','IN',22.7196,75.8577,330],['Bhopal','IN',23.2599,77.4126,330],
  ['Visakhapatnam','IN',17.6868,83.2185,330],['Patna','IN',25.5941,85.1376,330],
  ['Bhubaneswar','IN',20.2961,85.8245,330],['Thiruvananthapuram','IN',8.5241,76.9366,330],
  ['Mysuru','IN',12.2958,76.6394,330],['Mangaluru','IN',12.9141,74.8560,330],
  ['Udupi','IN',13.3409,74.7421,330],['Coimbatore','IN',11.0168,76.9558,330],
  ['Madurai','IN',9.9252,78.1198,330],['Varanasi','IN',25.3176,82.9739,330],
  ['Amritsar','IN',31.6340,74.8723,330],['Guwahati','IN',26.1445,91.7362,330],
  ['Dehradun','IN',30.3165,78.0322,330],['Shimla','IN',31.1048,77.1734,330],
  ['Panaji','IN',15.4909,73.8278,330],['Vadodara','IN',22.3072,73.1812,330],
  ['Nashik','IN',19.9975,73.7898,330],['Rajkot','IN',22.3039,70.8022,330],
  ['Berlin','DE',52.5200,13.4050,60],['Munich','DE',48.1351,11.5820,60],
  ['Frankfurt','DE',50.1109,8.6821,60],['Hamburg','DE',53.5511,9.9937,60],
  ['Zurich','CH',47.3769,8.5417,60],['London','GB',51.5074,-0.1278,0]
];

function initCityPresets(){
  const sel=document.getElementById('cityPresetSel');
  if(!sel||sel.options.length>1)return;
  CITY_PRESETS.forEach((p,idx)=>{
    sel.add(new Option(`${p[0]} (${p[1]})`, idx));
  });
}

function addCityDirect(name,country,lat,lon,utc_offset_min){
  if(cfg.cities.length>=12){toast('Max 12 cities reached — remove one first');return;}
  if(cfg.cities.some(c=>c.name.toLowerCase()===name.toLowerCase()&&c.country===country)){
    toast(name+' already in list');return;
  }
  cfg.cities.push({name,country,lat,lon,utc_offset_min});
  renderConfigForm();
  toast('Added '+name+' — click Save');
}

function pickPresetCity(val){
  if(val==='')return;
  const p=CITY_PRESETS[parseInt(val)];
  if(!p)return;
  addCityDirect(p[0],p[1],p[2],p[3],p[4]);
  document.getElementById('cityPresetSel').value='';
}

let citySearchTimer=null;
function renderSearchHits(hits){
  const box=document.getElementById('citySearchRes');
  box.innerHTML='';
  hits.slice(0,6).forEach(h=>{
    const sub=h.sub?` <span class="small">(${h.sub})</span>`:'';
    const div=document.createElement('div');
    div.className='list-item';
    div.innerHTML=`<span><b>${h.name}</b>, ${h.country}${sub} <span class="small">[${h.lat.toFixed(2)}, ${h.lon.toFixed(2)}]</span></span><button class="sec">+ Add</button>`;
    div.querySelector('button').onclick=()=>{
      addCityDirect(h.name,h.country,h.lat,h.lon,h.utc);
      document.getElementById('citySearch').value='';
      box.innerHTML='';
    };
    box.appendChild(div);
  });
}

function onCitySearch(){
  const q=document.getElementById('citySearch').value.trim();
  const box=document.getElementById('citySearchRes');
  if(q.length<2){box.innerHTML='';return;}
  const ql=q.toLowerCase();
  const localHits=CITY_PRESETS.filter(p=>p[0].toLowerCase().includes(ql)).map(p=>({
    name:p[0],country:p[1],lat:p[2],lon:p[3],utc:p[4],sub:'Preset'
  }));
  renderSearchHits(localHits);
  clearTimeout(citySearchTimer);
  citySearchTimer=setTimeout(async()=>{
    try{
      const r=await fetch(`https://geocoding-api.open-meteo.com/v1/search?name=${encodeURIComponent(q)}&count=6&language=en&format=json`);
      if(!r.ok)return;
      const d=await r.json();
      if(!d.results)return;
      const webHits=d.results.map(x=>({
        name:x.name,
        country:x.country_code||'--',
        lat:x.latitude,
        lon:x.longitude,
        utc:Math.round((x.utc_offset_seconds||0)/60)||((x.country_code==='IN')?330:60),
        sub:x.admin1||x.country||''
      }));
      const merged=[...localHits];
      webHits.forEach(w=>{
        if(!merged.some(m=>m.name.toLowerCase()===w.name.toLowerCase()&&m.country===w.country))merged.push(w);
      });
      renderSearchHits(merged);
    }catch(e){}
  },350);
}

function addCity(){
  const name=document.getElementById('addCityName').value.trim();
  const country=document.getElementById('addCityCC').value.trim()||'--';
  const lat=parseFloat(document.getElementById('addCityLat').value);
  const lon=parseFloat(document.getElementById('addCityLon').value);
  const utc_offset_min=parseInt(document.getElementById('addCityUtc').value)||0;
  if(!name||isNaN(lat)||isNaN(lon)){toast('Fill name, lat & lon');return;}
  cfg.cities.push({name,country,lat,lon,utc_offset_min});
  renderConfigForm();toast('City added — click Save');
}
function delCity(i){if(cfg.cities.length<=2){toast('Keep at least 2 cities');return;}cfg.cities.splice(i,1);cfg.active_city_1=0;cfg.active_city_2=1;renderConfigForm();}
function addNews(){
  const name=document.getElementById('addNewsName').value.trim();
  const region=document.getElementById('addNewsReg').value.trim()||'WORLD';
  const url=document.getElementById('addNewsUrl').value.trim();
  if(!name||!url){toast('Enter name and RSS URL');return;}
  cfg.news_sources.push({name,region,url,enabled:true});renderConfigForm();
}
function delNews(i){cfg.news_sources.splice(i,1);renderConfigForm();}
function addRadio(){
  const name=document.getElementById('addRadioName').value.trim();
  const region=document.getElementById('addRadioReg').value.trim()||'MP3';
  const url=document.getElementById('addRadioUrl').value.trim();
  if(!name||!url){toast('Enter station name and MP3 URL');return;}
  cfg.radio_stations.push({name,region,url});
  document.getElementById('addRadioName').value='';
  document.getElementById('addRadioUrl').value='';
  renderConfigForm();toast('Station added — click Save');
}
function delRadio(i){if(cfg.radio_stations.length<=1){toast('Keep at least 1 station');return;}cfg.radio_stations.splice(i,1);cfg.active_radio_idx=0;renderConfigForm();}

async function saveAllConfig(){
  cfg.active_city_1=parseInt(document.getElementById('city1Sel').value);
  cfg.active_city_2=parseInt(document.getElementById('city2Sel').value);
  cfg.use_24h=document.getElementById('use24h').value==='1';
  cfg.dash_footer=parseInt(document.getElementById('dashFooter').value);
  cfg.tz_posix=document.getElementById('tzPosix').value.trim();
  cfg.tz_label=document.getElementById('tzLabel').value.trim();
  cfg.refresh_interval_min=parseInt(document.getElementById('refMin').value)||60;
  cfg.sync_interval_hours=parseInt(document.getElementById('syncHr').value)||2;
  cfg.quiet_start_hour=parseInt(document.getElementById('qStart').value)||23;
  cfg.quiet_end_hour=parseInt(document.getElementById('qEnd').value)||7;
  cfg.sht_temp_offset_c=parseFloat(document.getElementById('shtOff').value)||0;
  const gk=document.getElementById('geminiKey').value.trim();
  if(gk.length>0){
    toast('Verifying Gemini API key...');
    const gr=await api('/api/gemini/save',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({key:gk})});
    const gs=await gr.json().catch(()=>({}));
    if(!gr.ok){toast(gs.err||'Gemini API key verification failed');return;}
    document.getElementById('geminiKeyHint').textContent=gs.hint||'Saved';
    document.getElementById('geminiKey').value='';
  }
  cfg.quiet_hours_enabled=document.getElementById('qEnabled').checked;
  cfg.deep_sleep_on_battery=document.getElementById('deepSleep').checked;
  cfg.sound_feedback=document.getElementById('sndFb').checked;
  cfg.daily_art_auto_gen=document.getElementById('artAutoGen').checked;
  const r=await api('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(cfg)});
  toast(r.ok?'Configuration saved!':'Save failed');
}

async function clearGeminiKey(){
  const gr=await api('/api/gemini/save',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({key:''})});
  const gs=await gr.json().catch(()=>({}));
  document.getElementById('geminiKeyHint').textContent=gs.hint||'Not set';
  document.getElementById('geminiKey').value='';
  toast(gr.ok?'Gemini key cleared':'Clear failed');
}

async function scanWifi(){
  document.getElementById('scanMsg').textContent='Scanning...';
  const r=await api('/api/wifi/scan');const nets=await r.json();
  document.getElementById('scanMsg').textContent=`Found ${nets.length} networks`;
  const list=document.getElementById('scanList');list.innerHTML='';
  nets.forEach(n=>{
    list.innerHTML+=`<div class="list-item"><span><b>${n.ssid}</b> (${n.rssi} dBm)</span><button class="sec" onclick="document.getElementById('wifiSsid').value='${n.ssid.replace(/'/g,"\\'")}'">Select</button></div>`;
  });
}

async function saveWifi(){
  const ssid=document.getElementById('wifiSsid').value.trim();
  const pass=document.getElementById('wifiPass').value;
  const pin=document.getElementById('newPin').value.trim();
  const r=await api('/api/wifi/save',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({ssid,pass,pin})});
  toast(r.ok?'Wi-Fi & PIN saved! Click Exit & Display to connect.':'Save failed');
}

async function syncBrowserTime(){
  const epoch=Math.floor(Date.now()/1000);
  const r=await api('/api/time',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({epoch})});
  toast(r.ok?'RTC synced from browser!':'Failed');
}

function processPhoto(){
  const file=document.getElementById('photoFile').files[0];
  if(!file)return;
  document.getElementById('photoName').value=file.name.replace(/\.[^.]+$/,'')+'.s6';
  const img=new Image();
  img.onload=()=>{
    const cv=document.getElementById('previewCanvas'), ctx=cv.getContext('2d');
    const sc=Math.max(600/img.width,400/img.height);
    const nw=img.width*sc, nh=img.height*sc;
    ctx.fillStyle='#fff';ctx.fillRect(0,0,600,400);
    ctx.drawImage(img,(600-nw)/2,(400-nh)/2,nw,nh);
    const id=ctx.getImageData(0,0,600,400), d=id.data;
    const f=new Float32Array(d.length);
    for(let i=0;i<d.length;i++) f[i]=d[i];
    const idxArr=new Uint8Array(600*400);
    for(let y=0;y<400;y++){
      for(let x=0;x<600;x++){
        const p=(y*600+x)*4;
        const r=Math.max(0,Math.min(255,f[p])),g=Math.max(0,Math.min(255,f[p+1])),b=Math.max(0,Math.min(255,f[p+2]));
        let bi=0,bd=1e12;
        for(let k=0;k<6;k++){const dr=r-S6[k][0],dg=g-S6[k][1],db=b-S6[k][2];const dist=dr*dr*.3+dg*dg*.59+db*db*.11;if(dist<bd){bd=dist;bi=k;}}
        idxArr[y*600+x]=bi;
        const pr=S6[bi][0],pg=S6[bi][1],pb=S6[bi][2];
        d[p]=pr;d[p+1]=pg;d[p+2]=pb;d[p+3]=255;
        const er=r-pr,eg=g-pg,eb=b-pb;
        const spread=(nx,ny,w)=>{if(nx<0||nx>=600||ny>=400)return;const q=(ny*600+nx)*4;f[q]+=er*w;f[q+1]+=eg*w;f[q+2]+=eb*w;};
        spread(x+1,y,7/16);spread(x-1,y+1,3/16);spread(x,y+1,5/16);spread(x+1,y+1,1/16);
      }
    }
    ctx.putImageData(id,0,0);
    // Pack S6IM header (12 bytes) + 120,000 bytes (4bpp)
    const out=new Uint8Array(12+120000);
    out[0]=83;out[1]=54;out[2]=73;out[3]=77; // "S6IM"
    out[4]=600&255;out[5]=600>>8;out[6]=400&255;out[7]=400>>8;out[8]=4;
    for(let i=0;i<240000;i+=2) out[12+(i>>1)]=(idxArr[i]<<4)|idxArr[i+1];
    lastS6Bytes=out;
    toast('Spectra 6 preview ready!');
  };
  img.src=URL.createObjectURL(file);
}

async function uploadPhoto(){
  if(!lastS6Bytes){toast('Choose a photo first');return;}
  const name=document.getElementById('photoName').value.trim()||'photo.s6';
  const fd=new FormData();
  fd.append('file',new Blob([lastS6Bytes],{type:'application/octet-stream'}),name);
  const r=await api('/api/photos/upload',{method:'POST',body:fd});
  toast(r.ok?'Photo uploaded to desk!':'Upload failed');
  if(r.ok) loadPhotos();
}

async function loadPhotos(){
  const r=await api('/api/photos');const arr=await r.json();
  const el=document.getElementById('photosList');el.innerHTML='';
  arr.forEach(p=>{
    el.innerHTML+=`<div class="list-item"><span><b>${p.name}</b> <span class="small">(${p.sd?'SD':'Flash'})</span></span><button class="danger" onclick="delPhoto('${p.name}')">Delete</button></div>`;
  });
}
async function delPhoto(name){
  await api('/api/photos/delete?name='+encodeURIComponent(name),{method:'POST'});
  loadPhotos();toast('Deleted');
}

async function uploadOta(){
  const f=document.getElementById('otaFile').files[0];
  if(!f){toast('Pick a .bin file');return;}
  const fd=new FormData();fd.append('firmware',f,f.name);
  toast('Flashing OTA... do not unplug');
  const r=await api('/api/ota',{method:'POST',body:fd});
  toast(r.ok?'OTA complete — rebooting!':'OTA failed');
}

async function exitPortal(){
  await api('/api/exit',{method:'POST'});
  toast('Returning to Desk Display...');
}

initLoad();
</script>
</body>
</html>
)rawliteral";

bool WebPortal::start(ConfigManager& cfgMgr, ContentStore& store, HwManager& hw,
                      DeviceConfig& cfg, RuntimeState& state, bool forceApMode) {
    if (_running) return true;
    _cfgMgr = &cfgMgr;
    _store  = &store;
    _hw     = &hw;
    _cfg    = &cfg;
    _state  = &state;
    _configChanged = false;
    _photoUploaded = false;
    _exitRequested = false;

    // Generate fresh session token for this portal activation
    char tokBuf[25];
    snprintf(tokBuf, sizeof(tokBuf), "%08lx%08lx%08lx",
             (unsigned long)esp_random(), (unsigned long)esp_random(), (unsigned long)esp_random());
    _sessionToken = String(tokBuf);

    bool connectedSta = false;
    if (!forceApMode && cfgMgr.hasWifiCredentials()) {
        WiFi.mode(WIFI_STA);
        WiFi.begin(cfgMgr.getWifiSsid().c_str(), cfgMgr.getWifiPassword().c_str());
        uint32_t t0 = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - t0 < 8000) {
            delay(150);
        }
        connectedSta = (WiFi.status() == WL_CONNECTED);
    }

    if (connectedSta) {
        _isApMode = false;
        MDNS.begin("m5desk");
        String ip = WiFi.localIP().toString();
        snprintf(state.portal_url, sizeof(state.portal_url), "http://%s", ip.c_str());
        state.portal_ssid[0] = '\0';
        state.portal_pass[0] = '\0';
        state.portal_is_ap   = false;
        state.wifi_connected = true;
    } else {
        // Secure first-boot / fallback WPA2 SoftAP with random per-session password
        _isApMode = true;
        String apSsid = "M5PaperDesk-" + cfgMgr.getDeviceSuffix();
        String apPass = cfgMgr.generateRandomApPassword();

        WiFi.disconnect(true, false);
        WiFi.mode(WIFI_AP_STA); // AP_STA allows scanning nearby Wi-Fi networks!
        WiFi.softAP(apSsid.c_str(), apPass.c_str());
        delay(200);

        IPAddress apIp = WiFi.softAPIP();
        _dns.start(53, "*", apIp);

        strncpy(state.portal_ssid, apSsid.c_str(), sizeof(state.portal_ssid) - 1);
        strncpy(state.portal_pass, apPass.c_str(), sizeof(state.portal_pass) - 1);
        snprintf(state.portal_url, sizeof(state.portal_url), "http://%s", apIp.toString().c_str());
        state.portal_is_ap   = true;
        state.wifi_connected = false;
    }

    registerRoutes();
    _server.begin();
    _running = true;
    touchActivity();
    Serial.printf("[PORTAL] Started (%s) at %s\n", _isApMode ? "Secure WPA2 AP" : "LAN STA", state.portal_url);
    return true;
}

bool WebPortal::isAuthenticated() {
    if (!_cfgMgr || !_cfgMgr->hasAdminPin()) return true; // First-boot setup before PIN is set
    if (_server.hasHeader("X-Auth-Token")) {
        return _server.header("X-Auth-Token") == _sessionToken;
    }
    return false;
}

void WebPortal::registerRoutes() {
    const char* headerKeys[] = {"X-Auth-Token"};
    _server.collectHeaders(headerKeys, 1);

    _server.on("/", HTTP_GET, [this]() { handleRoot(); });
    _server.on("/api/status", HTTP_GET, [this]() { handleStatus(); });
    _server.on("/api/login", HTTP_POST, [this]() { handleLogin(); });
    _server.on("/api/wifi/scan", HTTP_GET, [this]() { handleWifiScan(); });
    _server.on("/api/wifi/save", HTTP_POST, [this]() { handleSaveWifi(); });
    _server.on("/api/gemini/status", HTTP_GET, [this]() {
        touchActivity();
        if (!isAuthenticated()) { _server.send(401, "application/json", "{\"err\":\"auth\"}"); return; }
        String k = _cfgMgr->getGeminiApiKey();
        bool valid = ConfigManager::isValidGeminiApiKeyFormat(k);
        String hint = "Not set";
        if (valid) {
            hint = k.substring(0, 4) + "..." + k.substring(k.length() - 4) + " (len " + String(k.length()) + ")";
        } else if (k.length() > 0) {
            hint = "Invalid format (len " + String(k.length()) + ")";
        }
        _server.send(200, "application/json", "{\"set\":" + String(valid ? "true" : "false") + ",\"hint\":\"" + hint + "\"}");
    });
    _server.on("/api/gemini/save", HTTP_POST, [this]() {
        touchActivity();
        if (!isAuthenticated()) { _server.send(401, "application/json", "{\"err\":\"auth\"}"); return; }
        JsonDocument doc;
        if (deserializeJson(doc, _server.arg("plain"))) { _server.send(400, "application/json", "{\"err\":\"json\"}"); return; }
        String k = doc["key"] | "";
        k.trim();
        if (k.length() >= 2 && ((k.startsWith("\"") && k.endsWith("\"")) || (k.startsWith("'") && k.endsWith("'")))) {
            k = k.substring(1, k.length() - 1);
            k.trim();
        }
        if (k.length() > 0) {
            if (!ConfigManager::isValidGeminiApiKeyFormat(k)) {
                _server.send(400, "application/json", "{\"err\":\"Invalid key format (expected AIza... or AQ....)\"}");
                return;
            }
            if (WiFi.status() != WL_CONNECTED) {
                _server.send(400, "application/json", "{\"err\":\"Connect device to Wi-Fi first to verify API key\"}");
                return;
            }
            String verifyErr;
            if (!NetSync::verifyGeminiApiKey(k, verifyErr)) {
                JsonDocument errOut;
                errOut["err"] = verifyErr.length() ? verifyErr : "API key verification failed";
                String errJson;
                serializeJson(errOut, errJson);
                _server.send(400, "application/json", errJson);
                return;
            }
        }
        bool ok = _cfgMgr->setGeminiApiKey(k);
        if (ok) _state->has_gemini_key = _cfgMgr->hasGeminiApiKey();
        String hint = ConfigManager::isValidGeminiApiKeyFormat(k)
                          ? (k.substring(0, 4) + "..." + k.substring(k.length() - 4) + " (len " + String(k.length()) + ")")
                          : "Not set";
        _server.send(ok ? 200 : 500, "application/json", ok ? ("{\"ok\":true,\"hint\":\"" + hint + "\"}") : "{\"err\":\"nvs\"}");
    });
    _server.on("/api/config", HTTP_GET, [this]() { handleGetConfig(); });
    _server.on("/api/config", HTTP_POST, [this]() { handleSaveConfig(); });
    _server.on("/api/time", HTTP_POST, [this]() { handleSetTime(); });
    _server.on("/api/photos", HTTP_GET, [this]() { handleListPhotos(); });
    _server.on("/api/photos/upload", HTTP_POST,
               [this]() { handleUploadPhotoDone(); },
               [this]() { handleUploadPhotoData(); });
    _server.on("/api/photos/delete", HTTP_POST, [this]() { handleDeletePhoto(); });
    _server.on("/api/ota", HTTP_POST,
               [this]() { handleOtaDone(); },
               [this]() { handleOtaData(); });
    _server.on("/api/exit", HTTP_POST, [this]() {
        touchActivity();
        if (!isAuthenticated()) { _server.send(401, "application/json", "{\"err\":\"auth\"}"); return; }
        _exitRequested = true;
        _server.send(200, "application/json", "{\"ok\":true}");
    });

    // Captive portal catch-all redirect
    _server.onNotFound([this]() {
        touchActivity();
        if (_isApMode) {
            _server.sendHeader("Location", _state->portal_url, true);
            _server.send(302, "text/plain", "");
        } else {
            _server.send(404, "text/plain", "Not Found");
        }
    });
}

void WebPortal::handleRoot() {
    touchActivity();
    _server.send_P(200, "text/html; charset=utf-8", PORTAL_HTML);
}

void WebPortal::handleStatus() {
    touchActivity();
    JsonDocument doc;
    doc["wifi_connected"]  = _state->wifi_connected;
    doc["wifi_configured"] = _cfgMgr->hasWifiCredentials();
    doc["pin_required"]    = _cfgMgr->hasAdminPin();
    doc["ip"]              = _state->portal_url;
    doc["battery_pct"]     = _state->battery_pct;
    doc["battery_mv"]      = _state->battery_mv;
    doc["usb"]             = _state->usb_powered;
    doc["sd"]              = _state->sd_available;
    doc["sht_valid"]       = _state->sht.valid;
    doc["sht_temp"]        = _state->sht.temp_c;
    doc["sht_hum"]         = _state->sht.humidity;
    doc["total_refreshes"] = _state->total_refreshes;
    doc["daily_refreshes"] = _state->daily_refreshes;

    String out;
    serializeJson(doc, out);
    _server.send(200, "application/json", out);
}

void WebPortal::handleLogin() {
    touchActivity();
    JsonDocument doc;
    if (deserializeJson(doc, _server.arg("plain"))) {
        _server.send(400, "application/json", "{\"err\":\"json\"}");
        return;
    }
    String pin = doc["pin"] | "";
    if (_cfgMgr->verifyAdminPin(pin)) {
        String resp = "{\"token\":\"" + _sessionToken + "\"}";
        _server.send(200, "application/json", resp);
    } else {
        _server.send(401, "application/json", "{\"err\":\"bad_pin\"}");
    }
}

void WebPortal::handleWifiScan() {
    touchActivity();
    if (!isAuthenticated()) { _server.send(401, "application/json", "{\"err\":\"auth\"}"); return; }
    int n = WiFi.scanNetworks();
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();
    for (int i = 0; i < n && i < 15; ++i) {
        JsonObject o = arr.add<JsonObject>();
        o["ssid"] = WiFi.SSID(i);
        o["rssi"] = WiFi.RSSI(i);
        o["enc"]  = (int)WiFi.encryptionType(i);
    }
    WiFi.scanDelete();
    String out;
    serializeJson(doc, out);
    _server.send(200, "application/json", out);
}

void WebPortal::handleSaveWifi() {
    touchActivity();
    if (!isAuthenticated()) { _server.send(401, "application/json", "{\"err\":\"auth\"}"); return; }
    JsonDocument doc;
    if (deserializeJson(doc, _server.arg("plain"))) {
        _server.send(400, "application/json", "{\"err\":\"json\"}");
        return;
    }
    String ssid = doc["ssid"] | "";
    String pass = doc["pass"] | "";
    String pin  = doc["pin"]  | "";

    if (ssid.length() > 0) {
        _cfgMgr->setWifiCredentials(ssid, pass);
        _state->wifi_configured = true;
        _configChanged = true;
    }
    if (pin.length() >= 4) {
        _cfgMgr->setAdminPin(pin);
    }
    _server.send(200, "application/json", "{\"ok\":true}");
}

void WebPortal::handleGetConfig() {
    touchActivity();
    if (!isAuthenticated()) { _server.send(401, "application/json", "{\"err\":\"auth\"}"); return; }
    _server.send(200, "application/json", _cfgMgr->exportConfigJson(*_cfg));
}

void WebPortal::handleSaveConfig() {
    touchActivity();
    if (!isAuthenticated()) { _server.send(401, "application/json", "{\"err\":\"auth\"}"); return; }
    if (_cfgMgr->importConfigJson(_server.arg("plain"), *_cfg)) {
        _cfgMgr->saveConfig(*_cfg);
        _hw->applyTimezone(_cfg->tz_posix);
        _configChanged = true;
        _server.send(200, "application/json", "{\"ok\":true}");
    } else {
        _server.send(400, "application/json", "{\"err\":\"invalid\"}");
    }
}

void WebPortal::handleSetTime() {
    touchActivity();
    if (!isAuthenticated()) { _server.send(401, "application/json", "{\"err\":\"auth\"}"); return; }
    JsonDocument doc;
    if (deserializeJson(doc, _server.arg("plain"))) {
        _server.send(400, "application/json", "{\"err\":\"json\"}");
        return;
    }
    time_t ep = (time_t)(doc["epoch"] | 0);
    if (ep > 1700000000) {
        _hw->setRtcFromEpoch(ep, _cfg->tz_posix);
        _configChanged = true;
        _server.send(200, "application/json", "{\"ok\":true}");
    } else {
        _server.send(400, "application/json", "{\"err\":\"bad_epoch\"}");
    }
}

void WebPortal::handleListPhotos() {
    touchActivity();
    if (!isAuthenticated()) { _server.send(401, "application/json", "{\"err\":\"auth\"}"); return; }
    auto list = _store->listPhotos();
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();
    for (const auto& p : list) {
        JsonObject o = arr.add<JsonObject>();
        o["name"] = p.name;
        o["sd"]   = p.onSd;
    }
    String out;
    serializeJson(doc, out);
    _server.send(200, "application/json", out);
}

void WebPortal::handleUploadPhotoData() {
    touchActivity();
    HTTPUpload& up = _server.upload();
    if (up.status == UPLOAD_FILE_START) {
        _photoUploadOk = false;
        _uploadFilename = up.filename;
        _uploadLen = 0;
        if (!_uploadBuf) {
            _uploadCap = MAX_UPLOAD_S6_BYTES;
            _uploadBuf = (uint8_t*)ps_malloc(_uploadCap);
        }
    } else if (up.status == UPLOAD_FILE_WRITE) {
        if (_uploadBuf && _uploadLen + up.currentSize <= _uploadCap) {
            memcpy(_uploadBuf + _uploadLen, up.buf, up.currentSize);
            _uploadLen += up.currentSize;
        }
    } else if (up.status == UPLOAD_FILE_END) {
        if (isAuthenticated() && _uploadBuf && _uploadLen > 12) {
            _photoUploadOk = _store->saveS6Photo(_uploadFilename, _uploadBuf, _uploadLen, true);
            if (_photoUploadOk) _photoUploaded = true;
        }
    }
}

void WebPortal::handleUploadPhotoDone() {
    touchActivity();
    if (!isAuthenticated()) { _server.send(401, "application/json", "{\"err\":\"auth\"}"); return; }
    if (_photoUploadOk) {
        _server.send(200, "application/json", "{\"ok\":true}");
    } else {
        _server.send(400, "application/json", "{\"err\":\"upload_failed\"}");
    }
}

void WebPortal::handleDeletePhoto() {
    touchActivity();
    if (!isAuthenticated()) { _server.send(401, "application/json", "{\"err\":\"auth\"}"); return; }
    String name = _server.arg("name");
    bool ok = _store->deletePhoto(name);
    _server.send(ok ? 200 : 400, "application/json", ok ? "{\"ok\":true}" : "{\"err\":\"delete\"}");
}

void WebPortal::handleOtaData() {
    touchActivity();
    if (!isAuthenticated()) return;
    HTTPUpload& up = _server.upload();
    if (up.status == UPLOAD_FILE_START) {
        Update.begin(UPDATE_SIZE_UNKNOWN);
    } else if (up.status == UPLOAD_FILE_WRITE) {
        Update.write(up.buf, up.currentSize);
    } else if (up.status == UPLOAD_FILE_END) {
        Update.end(true);
    }
}

void WebPortal::handleOtaDone() {
    touchActivity();
    if (!isAuthenticated()) { _server.send(401, "application/json", "{\"err\":\"auth\"}"); return; }
    bool ok = !Update.hasError();
    _server.send(ok ? 200 : 500, "application/json", ok ? "{\"ok\":true}" : "{\"err\":\"ota\"}");
    if (ok) {
        delay(800);
        ESP.restart();
    }
}

void WebPortal::loop() {
    if (!_running) return;
    if (_isApMode) _dns.processNextRequest();
    _server.handleClient();
}

uint32_t WebPortal::idleSeconds() const {
    if (!_running) return 0;
    return (millis() - _lastActivityMs) / 1000UL;
}

void WebPortal::stop() {
    if (!_running) return;
    _server.stop();
    if (_isApMode) {
        _dns.stop();
        WiFi.softAPdisconnect(true);
    } else {
        MDNS.end();
    }
    if (_uploadBuf) {
        free(_uploadBuf);
        _uploadBuf = nullptr;
        _uploadCap = 0;
    }
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);
    _running = false;
    if (_state) _state->wifi_connected = false;
    Serial.println("[PORTAL] Stopped and Wi-Fi shut down");
}
