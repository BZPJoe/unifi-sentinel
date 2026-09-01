#include "services/wifi_portal.h"

#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include <esp_system.h>

#include <cstdio>

#include "config.h"
#include "services/settings.h"

extern "C" {
extern const uint8_t _binary_data_horton_web_logo_png_start[] asm(
    "_binary_data_horton_web_logo_png_start");
extern const uint8_t _binary_data_horton_web_logo_png_end[] asm(
    "_binary_data_horton_web_logo_png_end");
}

namespace services {
namespace {

WiFiManager manager;
bool managerConfigured = false;
bool lanPortalStarted = false;
bool settingsChanged = false;
bool refreshRequested = false;
bool updateRequested = false;
String updaterStatus = "Automatic GitHub updates enabled";
UnifiSnapshot telemetry;

char hostValue[65] = {};
char keyValue[193] = {};
char siteValue[65] = {};
char enhancedValue[129] = {};
char pollValue[5] = {};
char brightnessValue[5] = {};
char latencyValue[5] = {};

constexpr char kHostAttrs[] =
    "maxlength=64 autocapitalize=off autocorrect=off spellcheck=false";
constexpr char kKeyAttrs[] =
    "type=password maxlength=192 autocomplete=new-password autocapitalize=off "
    "autocorrect=off spellcheck=false";
constexpr char kSiteAttrs[] =
    "maxlength=64 autocapitalize=off autocorrect=off spellcheck=false";
constexpr char kEnhancedAttrs[] =
    "type=password maxlength=128 autocomplete=new-password autocapitalize=off "
    "autocorrect=off spellcheck=false";
constexpr char kPollAttrs[] = "type=number min=5 max=300 step=1";
constexpr char kBrightnessAttrs[] = "type=number min=20 max=255 step=5";
constexpr char kLatencyAttrs[] = "type=number min=10 max=999 step=5";

WiFiManagerParameter hostParam("sentinel_host", "UniFi console IP / hostname",
                               hostValue, 64, kHostAttrs);
WiFiManagerParameter keyParam("sentinel_key", "Read-only API key", keyValue,
                              192, kKeyAttrs);
WiFiManagerParameter siteParam("sentinel_site", "Site ID (blank = auto)",
                               siteValue, 64, kSiteAttrs);
WiFiManagerParameter enhancedParam(
    "sentinel_enhanced", "Enhanced UDM token (optional)", enhancedValue, 128,
    kEnhancedAttrs);
WiFiManagerParameter pollParam("sentinel_poll", "Refresh interval (seconds)",
                               pollValue, 4, kPollAttrs);
WiFiManagerParameter brightnessParam("sentinel_bright", "Screen brightness",
                                     brightnessValue, 4, kBrightnessAttrs);
WiFiManagerParameter latencyParam("sentinel_warn", "WAN warning (ms)",
                                  latencyValue, 4, kLatencyAttrs);

constexpr char kPortalCss[] = R"css(
html{background:#000;color-scheme:dark}
:root{--cyan:#28cfff;--cyan2:#9beaff;--blue:#0b557b;--green:#45ed72;--amber:#ffbd22;--red:#ff665e;--steel:#7c858b}
*{box-sizing:border-box}
body{min-height:100vh;margin:0;color:#f1f5f7;background:radial-gradient(circle at 50% -15%,#28343b 0,#0b1013 34%,#000 75%);font-family:Arial,Helvetica,sans-serif}
.wrap{width:calc(100% - 28px);max-width:570px;margin:0 auto;padding:24px 0 58px}
.wrap>h1,.wrap>h3{color:#fff;letter-spacing:.08em;text-transform:uppercase}
.hero{position:relative;overflow:hidden;padding:22px 20px 20px;margin-bottom:20px;border:1px solid #68737a;border-radius:15px;background:linear-gradient(145deg,#20272b,#070a0c 58%,#141a1e);box-shadow:0 16px 42px #000,inset 0 1px 0 #5d6870;text-align:center}
.hero:after{content:"";position:absolute;top:-70%;bottom:-70%;left:-40%;width:25%;transform:rotate(18deg);background:linear-gradient(90deg,transparent,#fff2,transparent);animation:shine 7s ease-in-out infinite}
.hero-logo{display:block;width:min(100%,360px);height:auto;margin:0 auto 9px;filter:drop-shadow(0 5px 11px #000)}
.hero h1{margin:7px 0 4px;color:#fff;font-size:1.62rem;letter-spacing:.15em;text-transform:uppercase;text-shadow:0 1px 0 #7f8990}
.hero p{margin:0;color:var(--cyan2);font-size:.71rem;font-weight:800;letter-spacing:.18em;text-transform:uppercase}
.scope{position:relative;width:116px;height:116px;margin:18px auto 4px;border:1px solid #278cb6;border-radius:50%;background:repeating-radial-gradient(circle,#0000 0 16px,#0b4562 17px,#0000 18px),linear-gradient(#0000 49%,#075078 50%,#0000 52%),linear-gradient(90deg,#0000 49%,#075078 50%,#0000 52%),#01070b;box-shadow:inset 0 0 28px #000,0 0 22px #0ac8ff3d}
.scope:before{content:"";position:absolute;left:50%;bottom:50%;width:2px;height:48%;transform-origin:50% 100%;background:linear-gradient(to top,var(--cyan),#d8f8ff);box-shadow:0 0 9px var(--cyan);animation:sweep 3.2s linear infinite}
.scope:after{content:"";position:absolute;left:50%;top:50%;width:9px;height:9px;transform:translate(-50%,-50%);border-radius:50%;background:var(--green);box-shadow:0 0 13px var(--green)}
@keyframes sweep{to{transform:rotate(360deg)}}
@keyframes shine{0%,60%{left:-40%}85%,100%{left:130%}}
.card{padding:18px;margin:0 0 20px;border:1px solid #626d74;border-radius:13px;background:linear-gradient(145deg,#1b2226,#070a0c 58%,#11171a);box-shadow:0 14px 35px #000,inset 0 1px 0 #48535a}
.card h2{margin:0 0 4px;color:#fff;font-size:1.12rem;letter-spacing:.09em;text-transform:uppercase}
.kicker{margin:0 0 16px;color:#929ea5;font-size:.78rem;line-height:1.4}
.health{display:flex;align-items:center;justify-content:space-between;gap:12px;padding:13px 14px;margin:0 0 13px;border:1px solid #244b5e;border-radius:9px;background:#02090d}
.health small{display:block;color:#7c929d;font-size:.65rem;font-weight:800;letter-spacing:.16em;text-transform:uppercase}
.health strong{display:block;margin-top:3px;color:var(--green);font-size:1.27rem;letter-spacing:.1em;text-transform:uppercase}
.pulse{width:11px;height:11px;border-radius:50%;background:var(--green);box-shadow:0 0 16px var(--green)}
.metrics{display:grid;grid-template-columns:repeat(3,1fr);gap:8px}
.metric{min-width:0;padding:11px 8px;border:1px solid #34424a;border-radius:8px;background:linear-gradient(#121a1f,#05080a);text-align:center}
.metric span{display:block;color:#7f929c;font-size:.61rem;font-weight:800;letter-spacing:.1em;text-transform:uppercase}
.metric strong{display:block;margin-top:5px;color:var(--cyan2);font-size:1.14rem;white-space:nowrap}
label{display:block;margin:12px 0 5px;color:#dbe3e7;font-size:.74rem;font-weight:800;letter-spacing:.075em;text-transform:uppercase}
input,select{display:block;width:100%;height:45px;padding:9px 11px;margin:0;color:#fff;background:#0c1114;border:1px solid #64717a;border-radius:7px;font-size:1rem;outline:none}
input:focus,select:focus{border-color:var(--cyan);box-shadow:0 0 0 2px #20c9ff33}
.help{margin:6px 0 0;color:#74838b;font-size:.7rem;line-height:1.4}
.key-help{margin:8px 0 15px;border:1px solid #2b4552;border-radius:8px;background:#030b0f;color:#a8bac3;font-size:.74rem;line-height:1.5}
.key-help summary{display:flex;align-items:center;gap:8px;padding:9px 11px;color:var(--cyan2);font-weight:800;letter-spacing:.035em;cursor:pointer;list-style:none}
.key-help summary::-webkit-details-marker{display:none}
.key-help[open] summary{border-bottom:1px solid #20343e}
.key-help p{margin:0;padding:10px 12px}
.key-help a{color:var(--cyan);font-weight:800}
.info-icon{display:inline-grid;place-items:center;flex:0 0 18px;width:18px;height:18px;border:1px solid var(--cyan);border-radius:50%;color:var(--cyan);font-family:Georgia,serif;font-size:.76rem;font-weight:900;line-height:1}
.grid2{display:grid;grid-template-columns:1fr 1fr;gap:10px}
button,.button{display:block;width:100%;min-height:47px;padding:0 14px;margin:13px 0 0;color:#050708!important;background:linear-gradient(145deg,#fff,#9ba4a9 46%,#eef1f2 72%,#6e777d);border:1px solid #f5f7f8;border-radius:8px;font-size:.86rem;font-weight:900;line-height:47px;letter-spacing:.05em;text-align:center;text-decoration:none;text-transform:uppercase;text-shadow:0 1px 0 #fff;box-shadow:inset 0 1px 0 #fff,0 6px 17px #000;cursor:pointer}
button.danger{color:#210606!important;background:linear-gradient(145deg,#ffd8d4,#c77b74 48%,#f8d2cf);border-color:#ffd8d4}
.notice{padding:10px 12px;margin:13px 0 0;border-left:3px solid var(--cyan);background:#071116;color:#9fb4be;font-size:.75rem;line-height:1.45}
.system{display:grid;grid-template-columns:1fr 1.3fr;margin:0}
.system dt,.system dd{padding:9px 7px;margin:0;border-bottom:1px solid #283238;overflow-wrap:anywhere}
.system dt{color:#89969e;font-size:.71rem;font-weight:800;text-transform:uppercase}
.system dd{color:#fff;font-size:.82rem}
.actions{display:grid;grid-template-columns:repeat(3,1fr);gap:9px}
.actions .button,.actions button{margin-top:0}
.foot{margin:0 0 13px;color:#69777e;font-size:.68rem;line-height:1.45;text-align:center}
.project-foot{display:flex;flex-wrap:wrap;align-items:center;justify-content:center;gap:6px 9px;padding:3px 8px 0;color:#52636c;font-size:.68rem;letter-spacing:.025em;text-align:center}
.project-foot a{color:#6eacbf;text-decoration:none;border-bottom:1px solid #244955}
.project-foot a:hover,.project-foot a:focus{color:var(--cyan2);border-bottom-color:var(--cyan)}
.project-foot .dot{color:#30434c}
.portal-back{position:sticky;top:12px;z-index:10;display:block;width:100%;padding:12px 14px;margin:0 0 18px;color:#050708!important;background:linear-gradient(145deg,#fff,#9ba4a9 46%,#eef1f2 72%,#6e777d);border:1px solid #f5f7f8;border-radius:8px;font-size:.86rem;font-weight:900;letter-spacing:.05em;text-align:center;text-decoration:none;text-transform:uppercase;text-shadow:0 1px 0 #fff;box-shadow:inset 0 1px 0 #fff,0 6px 17px #000}
.subpage-hero{position:relative;overflow:hidden;display:grid;grid-template-columns:1fr 68px;gap:15px;align-items:center;padding:18px;margin:0 0 20px;border:1px solid #68737a;border-radius:13px;background:linear-gradient(145deg,#20272b,#070a0c 58%,#141a1e);box-shadow:0 16px 42px #000,inset 0 1px 0 #5d6870}
.subpage-hero img{display:block;width:100%;max-width:300px;height:auto;filter:drop-shadow(0 5px 10px #000)}
.subpage-hero h1{margin:8px 0 4px;color:#fff;font-size:1.16rem;letter-spacing:.12em;text-transform:uppercase}
.subpage-hero p{margin:0;color:var(--cyan2);font-size:.67rem;font-weight:800;letter-spacing:.14em;text-transform:uppercase}
.mini-scope{position:relative;width:58px;height:58px;border:1px solid #278cb6;border-radius:50%;background:repeating-radial-gradient(circle,#0000 0 9px,#0b4562 10px,#0000 11px),linear-gradient(#0000 49%,#075078 50%,#0000 52%),linear-gradient(90deg,#0000 49%,#075078 50%,#0000 52%),#01070b;box-shadow:inset 0 0 18px #000,0 0 14px #0ac8ff3d}
.mini-scope:before{content:"";position:absolute;left:50%;bottom:50%;width:1px;height:47%;transform-origin:50% 100%;background:linear-gradient(to top,var(--cyan),#d8f8ff);box-shadow:0 0 7px var(--cyan);animation:sweep 3.2s linear infinite}
.mini-scope:after{content:"";position:absolute;left:50%;top:50%;width:5px;height:5px;transform:translate(-50%,-50%);border-radius:50%;background:var(--green);box-shadow:0 0 8px var(--green)}
.saved{color:var(--green)}
.error{color:var(--red)!important}.warn{color:var(--amber)!important}
.wrap>form{padding:0;margin:0 0 12px}.wrap>form>button{margin:0}
a{color:var(--cyan2)}
.msg{color:#dfe5e8;background:#071015;border-color:#34434a;border-left-color:var(--cyan)}
@media(prefers-reduced-motion:reduce){.scope:before,.hero:after{animation:none}}
@media(max-width:470px){.metrics{grid-template-columns:repeat(2,1fr)}.grid2,.actions{grid-template-columns:1fr}.hero h1{font-size:1.28rem}.card{padding:14px}.subpage-hero{grid-template-columns:1fr 52px;padding:14px}.mini-scope{width:48px;height:48px}.subpage-hero h1{font-size:1rem}}
)css";

constexpr char kPortalScript[] = R"js(
document.addEventListener('DOMContentLoaded',function(){
  const path=location.pathname;
  if(path==='/'||path==='')return;
  const wrap=document.querySelector('.wrap');
  if(!wrap||document.querySelector('.subpage-hero'))return;
  let title='Sentinel Settings';
  if(path==='/wifi'||path==='/0wifi')title='Network & Sentinel Settings';
  else if(path==='/info')title='System Information';
  const back=document.createElement('a');
  back.className='portal-back';back.href='/';back.textContent='\u2190 Back to UniFi Sentinel';
  const hero=document.createElement('section');hero.className='subpage-hero';
  hero.innerHTML='<div><img src="/horton-logo.png" width="360" height="120" alt="Horton Systems"><h1>'+title+'</h1><p>UniFi Network Operations Display</p></div><div class="mini-scope" aria-hidden="true"></div>';
  wrap.insertBefore(hero,wrap.firstChild);wrap.insertBefore(back,hero);
});
)js";

constexpr char kCustomHead[] =
    "<link rel='stylesheet' href='/sentinel-ui.css?v=4'>"
    "<script defer src='/sentinel-ui.js?v=4'></script>";

constexpr char kPageStart[] = R"html(<!doctype html><html lang="en"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1,user-scalable=no">
<meta name="format-detection" content="telephone=no"><title>UniFi Sentinel</title>
<link rel="stylesheet" href="/sentinel-ui.css?v=4"><script defer src="/sentinel-ui.js?v=4"></script></head><body><main class="wrap">
<section class="hero"><img class="hero-logo" src="/horton-logo.png" width="360" height="120" alt="Horton Systems"><h1>UniFi Sentinel</h1>
<p>Network Operations Display</p><div class="scope" aria-hidden="true"></div></section>
)html";

constexpr char kPageEndBeforeVersion[] = R"html(
<section class="card"><h2>Device controls</h2><p class="kicker">Network and recovery controls for this display.</p>
<div class="actions"><a class="button" href="/wifi">Configure Wi-Fi</a>
<form action="/sentinel/refresh" method="post"><button type="submit">Refresh now</button></form>
<form action="/sentinel/update-check" method="post"><button type="submit">Check updates</button></form></div>
<form action="/sentinel/reset" method="post" onsubmit="return confirm('Erase Wi-Fi and Sentinel settings?')"><button class="danger" type="submit">Factory reset display</button></form></section>
<p class="foot">The local API and Enhanced UDM tokens are stored only on this ESP32 and are never shown back in the browser. Telemetry stays on your LAN.</p>
<footer class="project-foot" aria-label="UniFi Sentinel project links"><span>UniFi Sentinel v)html";

constexpr char kPageEndAfterVersion[] = R"html(</span><span class="dot" aria-hidden="true">&bull;</span>
<a href="https://github.com/BZPJoe/unifi-sentinel" target="_blank" rel="noopener">GitHub</a><span class="dot" aria-hidden="true">&bull;</span>
<a href="https://github.com/BZPJoe/unifi-sentinel#readme" target="_blank" rel="noopener">Documentation</a><span class="dot" aria-hidden="true">&bull;</span>
<a href="https://github.com/BZPJoe/unifi-sentinel/issues/new/choose" target="_blank" rel="noopener">Report an issue</a></footer>
</main><script>
async function updateStatus(){try{const r=await fetch('/sentinel/status',{cache:'no-store'});const s=await r.json();
document.getElementById('health').textContent=s.health;document.getElementById('health').className=s.health==='NOMINAL'?'':'warn';
const set=(id,value)=>{const e=document.getElementById(id);if(e)e.textContent=value};
set('clients',s.clients);set('aps',s.ap);set('switches',s.sw);set('gateways',s.gw);
set('wanDown',s.wanDown);set('wanUp',s.wanUp);set('cpu',s.cpu);set('ram',s.ram);
set('storage',s.storage);set('temperature',s.temperature);set('ispLatency',s.ispLatency);
set('ispLatencyMax',s.ispLatencyMax);set('wanState',s.wanState);
set('ispUptime',s.ispUptime);set('ispName',s.ispName);
}catch(e){}}setInterval(updateStatus,5000);setTimeout(updateStatus,700);
</script></body></html>)html";

String htmlEscape(String value) {
  value.replace("&", "&amp;");
  value.replace("<", "&lt;");
  value.replace(">", "&gt;");
  value.replace("\"", "&quot;");
  value.replace("'", "&#39;");
  return value;
}

String jsonEscape(String value) {
  value.replace("\\", "\\\\");
  value.replace("\"", "\\\"");
  value.replace("\n", "\\n");
  value.replace("\r", "");
  return value;
}

const char* healthText() {
  if (WiFi.status() != WL_CONNECTED) return "WIFI OFF";
  if (!settingsHasApiKey()) return "CONFIGURE";
  if (!telemetry.valid) return telemetry.error.isEmpty() ? "CONNECTING" : "API ERROR";
  if (!telemetry.apiReachable) return "DEGRADED";
  if (telemetry.deviceTotal > 0 &&
      telemetry.deviceOnline != telemetry.deviceTotal) return "DEGRADED";
  const SentinelSettings settings = settingsGet();
  if (telemetry.gatewayCpuPct >= 90.0f ||
      telemetry.gatewayMemoryPct >= 92.0f ||
      telemetry.gatewayStoragePct >= 90.0f ||
      telemetry.gatewayTemperatureC >= 80.0f) return "DEGRADED";
  if (telemetry.ispAverageLatencyMs >= 0 &&
      telemetry.ispAverageLatencyMs > settings.latencyWarnMs) return "DEGRADED";
  if (telemetry.wanStateValid && !telemetry.wanPrimaryAlive) return "DEGRADED";
  if (telemetry.ispUptimePct >= 0.0f && telemetry.ispUptimePct < 99.0f)
    return "DEGRADED";
  return "NOMINAL";
}

String formatRate(uint64_t bitsPerSecond) {
  if (bitsPerSecond >= 1000000000ULL)
    return String(bitsPerSecond / 1000000000.0, 2) + " Gbps";
  if (bitsPerSecond >= 1000000ULL)
    return String(bitsPerSecond / 1000000.0, 2) + " Mbps";
  if (bitsPerSecond >= 1000ULL)
    return String(bitsPerSecond / 1000.0, 1) + " Kbps";
  return String(static_cast<unsigned long long>(bitsPerSecond)) + " bps";
}

String formatPercent(float value) {
  return value >= 0.0f ? String(value, 1) + "%" : "--";
}

void refreshParamValues() {
  const SentinelSettings settings = settingsGet();
  snprintf(hostValue, sizeof(hostValue), "%s", settings.consoleHost.c_str());
  keyValue[0] = '\0';
  enhancedValue[0] = '\0';
  snprintf(siteValue, sizeof(siteValue), "%s", settings.siteId.c_str());
  snprintf(pollValue, sizeof(pollValue), "%u", settings.pollSeconds);
  snprintf(brightnessValue, sizeof(brightnessValue), "%u", settings.brightness);
  snprintf(latencyValue, sizeof(latencyValue), "%u", settings.latencyWarnMs);
  hostParam.setValue(hostValue, 64);
  keyParam.setValue(keyValue, 192);
  siteParam.setValue(siteValue, 64);
  enhancedParam.setValue(enhancedValue, 128);
  pollParam.setValue(pollValue, 4);
  brightnessParam.setValue(brightnessValue, 4);
  latencyParam.setValue(latencyValue, 4);
}

bool saveValues(const String& host, const String& key, const String& site,
                const String& enhanced, long poll,
                long brightness, long latency) {
  SentinelSettings settings = settingsGet();
  settings.consoleHost = host;
  if (!key.isEmpty()) settings.apiKey = key;
  settings.siteId = site;
  if (!enhanced.isEmpty()) settings.enhancedToken = enhanced;
  settings.pollSeconds = static_cast<uint16_t>(poll);
  settings.brightness = static_cast<uint8_t>(brightness);
  settings.latencyWarnMs = static_cast<uint16_t>(latency);
  if (!settingsSave(settings)) return false;
  refreshParamValues();
  settingsChanged = true;
  refreshRequested = true;
  return true;
}

void onParamsSaved() {
  saveValues(hostParam.getValue(), keyParam.getValue(), siteParam.getValue(),
             enhancedParam.getValue(),
             String(pollParam.getValue()).toInt(),
             String(brightnessParam.getValue()).toInt(),
             String(latencyParam.getValue()).toInt());
}

void sendHomePage() {
  if (!manager.server) return;
  const SentinelSettings settings = settingsGet();
  manager.server->sendHeader("Cache-Control", "no-store, max-age=0");
  manager.server->setContentLength(CONTENT_LENGTH_UNKNOWN);
  manager.server->send(200, "text/html; charset=utf-8", "");
  manager.server->sendContent_P(kPageStart, sizeof(kPageStart) - 1);

  String live;
  live.reserve(3600);
  live += "<section class='card'><h2>Live UDM telemetry</h2><p class='kicker'>Gateway, WAN, ISP, and system health gathered entirely over your local network.</p>";
  live += "<div class='health'><div><small>System status</small><strong id='health'>";
  live += healthText();
  live += "</strong></div><span class='pulse'></span></div><div class='metrics'>";
  live += "<div class='metric'><span>Clients</span><strong id='clients'>" +
          String(telemetry.valid ? telemetry.clientTotal : 0) + "</strong></div>";
  live += "<div class='metric'><span>Access points</span><strong id='aps'>" +
          String(telemetry.apOnline) + "/" + String(telemetry.apTotal) + "</strong></div>";
  live += "<div class='metric'><span>Switches</span><strong id='switches'>" +
          String(telemetry.switchOnline) + "/" + String(telemetry.switchTotal) + "</strong></div>";
  live += "<div class='metric'><span>Gateways</span><strong id='gateways'>" +
          String(telemetry.gatewayOnline) + "/" + String(telemetry.gatewayTotal) + "</strong></div>";
  live += "<div class='metric'><span>WAN download</span><strong id='wanDown'>" +
          String(telemetry.gatewayStatsValid ? formatRate(telemetry.wanDownloadBps) : "--") + "</strong></div>";
  live += "<div class='metric'><span>WAN upload</span><strong id='wanUp'>" +
          String(telemetry.gatewayStatsValid ? formatRate(telemetry.wanUploadBps) : "--") + "</strong></div>";
  live += "<div class='metric'><span>UDM CPU</span><strong id='cpu'>" +
          formatPercent(telemetry.gatewayCpuPct) + "</strong></div>";
  live += "<div class='metric'><span>UDM RAM</span><strong id='ram'>" +
          formatPercent(telemetry.gatewayMemoryPct) + "</strong></div>";
  live += "<div class='metric'><span>UDM storage</span><strong id='storage'>" +
          formatPercent(telemetry.gatewayStoragePct) + "</strong></div>";
  live += "<div class='metric'><span>UDM temperature</span><strong id='temperature'>" +
          String(telemetry.gatewayTemperatureC >= 0.0f
                     ? String(telemetry.gatewayTemperatureC, 1) + " C"
                     : "--") +
          "</strong></div>";
  live += "<div class='metric'><span>ISP latency</span><strong id='ispLatency'>" +
          String(telemetry.ispAverageLatencyMs >= 0
                     ? String(telemetry.ispAverageLatencyMs) + " ms"
                     : "--") +
          "</strong></div>";
  live += "<div class='metric'><span>Max latency</span><strong id='ispLatencyMax'>" +
          String(telemetry.ispMaximumLatencyMs >= 0
                     ? String(telemetry.ispMaximumLatencyMs) + " ms"
                     : "--") +
          "</strong></div>";
  live += "<div class='metric'><span>WAN state</span><strong id='wanState'>" +
          String(telemetry.wanStateValid
                     ? (telemetry.wanPrimaryAlive ? "ONLINE" : "OFFLINE")
                     : "--") +
          "</strong></div>";
  live += "<div class='metric'><span>WAN uptime</span><strong id='ispUptime'>" +
          formatPercent(telemetry.ispUptimePct) + "</strong></div>";
  live += "<div class='metric'><span>ISP</span><strong id='ispName'>" +
          htmlEscape(telemetry.ispName.isEmpty() ? String("--")
                                                  : telemetry.ispName) +
          "</strong></div>";
  live += "<div class='metric'><span>Devices</span><strong>" +
          String(telemetry.deviceOnline) + "/" + String(telemetry.deviceTotal) +
          "</strong></div></div>";
  if (!telemetry.error.isEmpty()) {
    live += "<div class='notice'>" + htmlEscape(telemetry.error) + "</div>";
  }
  if (!settings.enhancedToken.isEmpty() &&
      !telemetry.enhancedError.isEmpty()) {
    live += "<div class='notice'>Enhanced UDM: " +
            htmlEscape(telemetry.enhancedError) + "</div>";
  }
  live += "</section>";
  manager.server->sendContent(live);

  String form;
  form.reserve(2300);
  form += "<section class='card'><h2>Sentinel settings</h2><p class='kicker'>Two local credentials unlock all telemetry. Tap an info icon before replacing a saved value.</p>";
  form += "<form action='/sentinel/save' method='post'>";
  form += "<label for='host'>UniFi console IP or hostname</label><input id='host' name='host' maxlength='64' value='" + htmlEscape(settings.consoleHost) + "' required>";
  form += "<p class='help'>Local console only; for example 192.168.1.1.</p>";
  form += "<label for='key'>Local Network API key</label><input id='key' name='key' type='password' maxlength='192' autocomplete='new-password' placeholder='";
  form += settings.apiKey.isEmpty() ? "Paste the API key" : "Saved — enter a value only to replace it";
  form += "'><p class='help'><span class='saved'>";
  form += settings.apiKey.isEmpty() ? "No key saved." : "A key is saved locally on the device.";
  form += "</span></p><details class='key-help'><summary><span class='info-icon'>i</span>About the local Network key</summary><p><strong>Source:</strong> your UDM Pro's UniFi Network application under Settings &rarr; Control Plane &rarr; Integrations. <strong>Connection:</strong> stays on your LAN and is sent only to the console above. <strong>Enables:</strong> devices, clients, AP/switch/gateway counts, WAN throughput, CPU, and RAM.</p></details>";
  form += "<label for='site'>Site ID</label><input id='site' name='site' maxlength='64' value='" + htmlEscape(settings.siteId) + "' placeholder='Auto-detect'><p class='help'>Leave blank to use the first Network site returned by the console.</p>";
  form += "<label for='enhanced'>Enhanced UDM bridge token</label><input id='enhanced' name='enhanced' type='password' maxlength='128' autocomplete='new-password' placeholder='";
  form += settings.enhancedToken.isEmpty()
              ? "Optional — enables enhanced local UDM telemetry"
              : "Saved — enter a value only to replace it";
  form += "'><p class='help'><span class='saved'>";
  form += settings.enhancedToken.isEmpty()
              ? "Not configured. CPU and RAM still use the supported API."
              : "Enhanced UDM monitoring is configured.";
  form += "</span></p><details class='key-help'><summary><span class='info-icon'>i</span>About the Enhanced UDM token</summary><p><strong>What it is:</strong> a unique random password generated by the optional Sentinel bridge installed on the UDM Pro. It does not come from any UniFi settings page. <strong>How to get it:</strong> run the <a href='https://github.com/BZPJoe/unifi-sentinel/tree/main/tools/enhanced-udm' target='_blank' rel='noopener'>Enhanced UDM installer</a> over SSH as root; the installer prints the token once for this field. <strong>Connection:</strong> LAN-only to the limited bridge on HTTPS port 9445. Nothing is sent to UniFi Site Manager or another cloud telemetry service. <strong>Enables:</strong> storage, temperature, ISP identity, WAN state, five-minute latency, and rolling 24-hour WAN uptime. If this page already says configured, do not replace it unless the bridge was reinstalled with a new token.</p></details>";
  form += "<div class='grid2'><div><label for='poll'>Refresh seconds</label><input id='poll' name='poll' type='number' min='5' max='300' step='1' value='" + String(settings.pollSeconds) + "'></div>";
  form += "<div><label for='bright'>Brightness</label><input id='bright' name='bright' type='number' min='20' max='255' step='5' value='" + String(settings.brightness) + "'></div></div>";
  form += "<label for='warn'>ISP latency warning (ms)</label><input id='warn' name='warn' type='number' min='10' max='999' step='5' value='" + String(settings.latencyWarnMs) + "'>";
  form += "<button class='primary' type='submit'>Save and apply</button></form></section>";
  manager.server->sendContent(form);

  String system;
  system.reserve(1000);
  system += "<section class='card'><h2>System</h2><p class='kicker'>Connection and firmware information.</p><dl class='system'>";
  system += "<dt>Wi-Fi</dt><dd>" + htmlEscape(WiFi.SSID().isEmpty() ? String("Setup access point") : WiFi.SSID()) + "</dd>";
  system += "<dt>IP address</dt><dd>" + (WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : String(config::kPortalIp)) + "</dd>";
  system += "<dt>Browser address</dt><dd>http://unifi-sentinel.local</dd>";
  system += "<dt>Firmware</dt><dd>" + String(config::kFirmwareVersion) + "</dd>";
  system += "<dt>Updates</dt><dd>" + htmlEscape(updaterStatus) + "</dd>";
  system += "<dt>API key</dt><dd>" + String(settings.apiKey.isEmpty() ? "Not configured" : "Saved (hidden)") + "</dd>";
  system += "<dt>Enhanced UDM</dt><dd>" + String(settings.enhancedToken.isEmpty() ? "Not configured" : "Enabled (token hidden)") + "</dd>";
  system += "<dt>Telemetry path</dt><dd>Local LAN only</dd>";
  system += "</dl></section>";
  manager.server->sendContent(system);
  manager.server->sendContent_P(kPageEndBeforeVersion,
                                sizeof(kPageEndBeforeVersion) - 1);
  manager.server->sendContent(String(config::kFirmwareVersion));
  manager.server->sendContent_P(kPageEndAfterVersion,
                                sizeof(kPageEndAfterVersion) - 1);
  manager.server->sendContent("");
}

void installRoutes() {
  if (!manager.server) return;
  manager.server->on("/", HTTP_GET, sendHomePage);
  manager.server->on("/sentinel-ui.css", HTTP_GET, []() {
    manager.server->sendHeader("Cache-Control", "public, max-age=86400");
    manager.server->send_P(200, PSTR("text/css; charset=utf-8"),
                           reinterpret_cast<PGM_P>(kPortalCss),
                           sizeof(kPortalCss) - 1);
  });
  manager.server->on("/sentinel-ui.js", HTTP_GET, []() {
    manager.server->sendHeader("Cache-Control", "public, max-age=86400");
    manager.server->send_P(200, PSTR("application/javascript; charset=utf-8"),
                           reinterpret_cast<PGM_P>(kPortalScript),
                           sizeof(kPortalScript) - 1);
  });
  manager.server->on("/horton-logo.png", HTTP_GET, []() {
    const size_t logoSize = static_cast<size_t>(
        _binary_data_horton_web_logo_png_end -
        _binary_data_horton_web_logo_png_start);
    manager.server->sendHeader("Cache-Control", "public, max-age=86400");
    manager.server->send_P(
        200, PSTR("image/png"),
        reinterpret_cast<PGM_P>(_binary_data_horton_web_logo_png_start),
        logoSize);
  });
  manager.server->on("/sentinel/save", HTTP_POST, []() {
    if (!saveValues(manager.server->arg("host"), manager.server->arg("key"),
                    manager.server->arg("site"), manager.server->arg("enhanced"),
                    manager.server->arg("poll").toInt(),
                    manager.server->arg("bright").toInt(),
                    manager.server->arg("warn").toInt())) {
      manager.server->send(400, "text/plain", "Could not save those settings.");
      return;
    }
    manager.server->sendHeader("Location", "/");
    manager.server->send(303, "text/plain", "");
  });
  manager.server->on("/sentinel/status", HTTP_GET, []() {
    String json = "{\"health\":\"" + String(healthText()) + "\"";
    json += ",\"clients\":" + String(telemetry.valid ? telemetry.clientTotal : 0);
    json += ",\"ap\":\"" + String(telemetry.apOnline) + "/" + String(telemetry.apTotal) + "\"";
    json += ",\"sw\":\"" + String(telemetry.switchOnline) + "/" + String(telemetry.switchTotal) + "\"";
    json += ",\"gw\":\"" + String(telemetry.gatewayOnline) + "/" + String(telemetry.gatewayTotal) + "\"";
    json += ",\"wanDown\":\"" + String(telemetry.gatewayStatsValid ? formatRate(telemetry.wanDownloadBps) : "--") + "\"";
    json += ",\"wanUp\":\"" + String(telemetry.gatewayStatsValid ? formatRate(telemetry.wanUploadBps) : "--") + "\"";
    json += ",\"cpu\":\"" + formatPercent(telemetry.gatewayCpuPct) + "\"";
    json += ",\"ram\":\"" + formatPercent(telemetry.gatewayMemoryPct) + "\"";
    json += ",\"storage\":\"" + formatPercent(telemetry.gatewayStoragePct) + "\"";
    json += ",\"temperature\":\"" + String(telemetry.gatewayTemperatureC >= 0.0f ? String(telemetry.gatewayTemperatureC, 1) + " C" : "--") + "\"";
    json += ",\"ispLatency\":\"" + String(telemetry.ispAverageLatencyMs >= 0 ? String(telemetry.ispAverageLatencyMs) + " ms" : "--") + "\"";
    json += ",\"ispLatencyMax\":\"" + String(telemetry.ispMaximumLatencyMs >= 0 ? String(telemetry.ispMaximumLatencyMs) + " ms" : "--") + "\"";
    json += ",\"wanState\":\"" + String(telemetry.wanStateValid ? (telemetry.wanPrimaryAlive ? "ONLINE" : "OFFLINE") : "--") + "\"";
    json += ",\"ispUptime\":\"" + formatPercent(telemetry.ispUptimePct) + "\"";
    json += ",\"ispName\":\"" + jsonEscape(telemetry.ispName.isEmpty() ? String("--") : telemetry.ispName) + "\"";
    json += ",\"error\":\"" + jsonEscape(telemetry.error) + "\"}";
    manager.server->sendHeader("Cache-Control", "no-store");
    manager.server->send(200, "application/json", json);
  });
  manager.server->on("/sentinel/refresh", HTTP_POST, []() {
    refreshRequested = true;
    manager.server->sendHeader("Location", "/");
    manager.server->send(303, "text/plain", "");
  });
  manager.server->on("/sentinel/update-check", HTTP_POST, []() {
    updateRequested = true;
    updaterStatus = "GitHub update check requested";
    manager.server->sendHeader("Location", "/");
    manager.server->send(303, "text/plain", "");
  });
  manager.server->on("/sentinel/reset", HTTP_POST, []() {
    manager.server->send(200, "text/html",
                         "<html><body style='background:#000;color:#fff;font-family:sans-serif;text-align:center;padding:60px'><h2>Sentinel reset</h2><p>The device is restarting in setup mode.</p></body></html>");
    delay(250);
    portalResetAndReboot();
  });
  manager.server->on("/update", HTTP_ANY, []() {
    manager.server->send(404, "text/plain", "Manual firmware upload is disabled.");
  });
}

void ensureManager() {
  if (managerConfigured) return;
  refreshParamValues();
  manager.setConfigPortalTimeout(config::kWifiPortalTimeoutSec);
  manager.setAPStaticIPConfig(IPAddress(192, 168, 4, 1),
                              IPAddress(192, 168, 4, 1),
                              IPAddress(255, 255, 255, 0));
  manager.setHostname(config::kPortalHostname);
  manager.setTitle("Horton UniFi Sentinel");
  manager.setCustomHeadElement(kCustomHead);
  manager.setWebServerCallback(installRoutes);
  manager.setSaveParamsCallback(onParamsSaved);
  manager.setShowInfoUpdate(false);
  manager.addParameter(&hostParam);
  manager.addParameter(&keyParam);
  manager.addParameter(&siteParam);
  manager.addParameter(&enhancedParam);
  manager.addParameter(&pollParam);
  manager.addParameter(&brightnessParam);
  manager.addParameter(&latencyParam);
  const char* menu[] = {"wifi", "info", "exit"};
  manager.setMenu(menu, sizeof(menu) / sizeof(menu[0]));
  managerConfigured = true;
}

void startLanPortal() {
  if (lanPortalStarted || WiFi.status() != WL_CONNECTED) return;
  manager.setConfigPortalBlocking(false);
  manager.startWebPortal();
  lanPortalStarted = true;
  MDNS.end();
  if (MDNS.begin(config::kPortalHostname)) MDNS.addService("http", "tcp", 80);
  Serial.printf("Sentinel settings: http://%s.local or http://%s\n",
                config::kPortalHostname, WiFi.localIP().toString().c_str());
}

}  // namespace

bool portalConnect() {
  ensureManager();
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  const bool connected = manager.autoConnect(config::kPortalApName);
  if (connected) startLanPortal();
  return connected;
}

void portalLoop() {
  ensureManager();
  if (WiFi.status() == WL_CONNECTED && !lanPortalStarted) startLanPortal();
  if (manager.getWebPortalActive() || manager.getConfigPortalActive()) {
    manager.process();
  }
}

void portalUpdateTelemetry(const UnifiSnapshot& snapshot) { telemetry = snapshot; }

bool portalConsumeSettingsChanged() {
  const bool value = settingsChanged;
  settingsChanged = false;
  return value;
}

bool portalConsumeRefreshRequest() {
  const bool value = refreshRequested;
  refreshRequested = false;
  return value;
}

bool portalConsumeUpdateRequest() {
  const bool value = updateRequested;
  updateRequested = false;
  return value;
}

void portalSetUpdaterStatus(const String& status) { updaterStatus = status; }

void portalResetAndReboot() {
  ensureManager();
  manager.resetSettings();
  settingsClear();
  WiFi.disconnect(true, true);
  delay(500);
  ESP.restart();
}

}  // namespace services
