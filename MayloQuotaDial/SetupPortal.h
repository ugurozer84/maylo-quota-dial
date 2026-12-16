#pragma once
// Maylo's on-device commissioning UI. Only a private disconnected AP is served.
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <esp_random.h>
#include <Preferences.h>

class MayloSetupPortal {
public:
  struct NetworkChange {
    String ssid;       // Empty: preserve. Nonempty: replace network and pass.
    String pass;       // Empty allowed only when markOpen is explicitly selected.
    bool markOpen = false;
  };
  struct Changes {
    NetworkChange primary, backup;
    bool clearBackup = false;
    NetworkChange extra[3];
    bool clearExtra[3]{};
    bool healthEnabled = false;
    bool voiceEnabled = false;
    uint8_t providerMask = 7; // Gemini=1, Claude=2, OpenAI=4
    uint16_t dwellSec[4]{5,5,5,8}; // Gemini, Claude, OpenAI, Overview
    String relayHost;  // Empty: preserve
    uint16_t relayPort = 0; // Zero: preserve
    String relayToken; // Empty: preserve
  };
  enum class Event : uint8_t { None, Saved, Cancelled, Expired, StartFailed };
  using SaveFn = bool (*)(const Changes&, void*); // Validate merged config; no reboot inside callback.
  static constexpr uint32_t lifetimeMs = 300000;
  static inline IPAddress address() { return IPAddress(192,168,4,1); }

  void setVoiceEnabled(bool enabled){if(!running_)voiceEnabled_=enabled;}
  void setExtras(uint8_t savedSlots,bool health){if(!active()){savedSlots_=savedSlots;healthEnabled_=health;}}
  bool setProviderMask(uint8_t mask) {
    if (running_ || mask<1 || mask>7) return false;
    providerMask_=mask; return true;
  }

  bool setDwellSeconds(const uint16_t (&secs)[4]) {
    if (running_) return false;
    for (const auto s:secs) if (s<3||s>60) return false;
    for (size_t i=0;i<4;i++) dwellSec_[i]=secs[i];
    return true;
  }

  static bool validSetupPassword(const char* pass){
    const auto len=strlen(pass);
    if(len<12||len>20)return false;
    for(size_t i=0;i<len;i++){const char c=pass[i];if(!((c>='0'&&c<='9')||(c>='A'&&c<='Z')))return false;}
    return true;
  }
  bool changeSetupPassword(const char* pass){
    if(running_||!validSetupPassword(pass))return false;
    Preferences p;
    if(!p.begin("maylo-setup",false))return false;
    bool ok=p.putString("ap-pass",pass)==strlen(pass);
    p.end();return ok;
  }

  bool begin(SaveFn save, void* context = nullptr) {
    if (running_ || !save) return false;
    callback_ = save; context_ = context; event_ = Event::None;
    prior_ = WiFi.getMode();
    // The relay worker must abstain from WiFi operations until the portal is closed.
    WiFi.disconnect(false,false);
    if (!WiFi.mode(WIFI_AP)) { stop(Event::StartFailed); return false; }
    // Wi-Fi enables the ESP32-S3 hardware entropy source.
    uint32_t suffix = esp_random() & 0xFFFFFFu;
    char nonce[33];
    hexRandom(nonce, 32);
    nonce_ = nonce;
    explicit_erase(nonce, sizeof(nonce));
    snprintf(ssid_, sizeof(ssid_), "MAYLO-SETUP-%06lX", (unsigned long)suffix);
    // Generate once using enabled radio entropy, then reuse across setup sessions.
    Preferences access;
    if(!access.begin("maylo-setup",false)){stop(Event::StartFailed);return false;}
    String saved=access.getString("ap-pass","");
    bool valid=validSetupPassword(saved.c_str());
    if(valid)memcpy(pass_,saved.c_str(),saved.length()+1);
    else{
      hexRandom(pass_,12);
      valid=access.putString("ap-pass",pass_)==12;
    }
    access.end();
    if(!valid){stop(Event::StartFailed);return false;}
    if (!WiFi.softAPConfig(address(),address(),IPAddress(255,255,255,0)) ||
        !WiFi.softAP(ssid_,pass_,6,false,1,false,WIFI_AUTH_WPA2_PSK,WIFI_CIPHER_TYPE_CCMP)) {
      stop(Event::StartFailed);
      return false;
    }
    if (!routes_) {
      http_.on("/", HTTP_GET, [this] { if (allow()) page(); });
      http_.on("/save", HTTP_POST, [this] { processSave(); });
      http_.on("/cancel", HTTP_POST, [this] { processCancel(); });
      http_.onNotFound([this] { if (allow()) reply(404,"Not found"); });
      routes_ = true;
    }
    http_.begin();
    opened_ = millis(); running_ = true; toStop_ = Event::None;
    return true;
  }
  void handle() {
    if (!running_) return;
    if (toStop_ != Event::None) {
      if (uint32_t(millis()-pendingAt_) >= 900) stop(toStop_);
      return;
    }
    if (uint32_t(millis()-opened_) >= lifetimeMs) { stop(Event::Expired); return; }
    http_.handleClient();
  }
  void cancel() { if (running_ && toStop_ == Event::None) stop(Event::Cancelled); }
  bool active() const { return running_; }
  Event takeEvent() { auto e=event_; event_=Event::None; return e; }
  const char* ssid() const { return running_?ssid_:""; }
  const char* passphrase() const { return running_?pass_:""; }
  uint32_t secondsLeft() const {
    uint32_t age=uint32_t(millis()-opened_);
    return running_ && age<lifetimeMs ? (lifetimeMs-age+999)/1000 : 0;
  }

  static bool validRelayHost(const String& text) {
    if (text.length()<7 || text.length()>15) return false;
    uint8_t bytes[4]{};
    size_t c=0;
    for (unsigned i=0;i<4;i++) {
      if (c>=text.length() || text[c]<'0'||text[c]>'9') return false;
      unsigned n=0, digits=0;
      const size_t start=c;
      while (c<text.length()&&text[c]>='0'&&text[c]<='9') {
        n=n*10+(text[c++]-'0'); if (++digits>3||n>255) return false;
      }
      if (digits>1 && text[start]=='0') return false;
      bytes[i]=static_cast<uint8_t>(n);
      if (i<3 && (c>=text.length()||text[c++]!='.')) return false;
    }
    if (c!=text.length() || bytes[3]==0 || bytes[3]==255) return false;
    return bytes[0]==10 || (bytes[0]==172&&bytes[1]>=16&&bytes[1]<=31) || (bytes[0]==192&&bytes[1]==168);
  }
  static bool validToken(const String& value) {
    if (value.length()<24 || value.length()>96) return false;
    for (size_t i=0;i<value.length();i++) {
      char c=value[i];
      if (!(c>='a'&&c<='z') && !(c>='A'&&c<='Z') && !(c>='0'&&c<='9') && c!='-' && c!='_') return false;
    }
    return true;
  }
  static bool validNetwork(const NetworkChange& n) {
    if (!n.ssid.length()) return !n.pass.length() && !n.markOpen;
    if (n.ssid.length()>32 || !clean(n.ssid)) return false;
    if (n.markOpen) return !n.pass.length();
    if (n.pass.length()==64) {
      for (size_t i=0;i<n.pass.length();i++) {
        char c=n.pass[i];
        if (!(c>='0'&&c<='9')&&!(c>='A'&&c<='F')&&!(c>='a'&&c<='f')) return false;
      }
      return true; // raw 64-hex WPA key
    }
    if (n.pass.length()<8 || n.pass.length()>63) return false;
    for (size_t i=0;i<n.pass.length();i++) {
      unsigned char c=n.pass[i]; if(c<32||c>126)return false;
    }
    return true;
  }

private:
  WebServer http_{address(),80};
  SaveFn callback_=nullptr; void* context_=nullptr;
  wifi_mode_t prior_=WIFI_OFF;
  Event event_=Event::None, toStop_=Event::None;
  uint32_t opened_=0, pendingAt_=0;
  bool running_=false, routes_=false;
  uint8_t providerMask_=7,savedSlots_=0;
  bool healthEnabled_=false;
  bool voiceEnabled_=false;
  uint16_t dwellSec_[4]{5,5,5,8};
  String nonce_{};
  char ssid_[28]{}, pass_[21]{};

  static void explicit_erase(char* ptr,size_t len) {
    volatile char* p=ptr; while(len--) *p++=0;
  }
  static void hexRandom(char* dst,size_t count) {
    static const char digits[]="0123456789ABCDEF";
    uint32_t r=0;
    for(size_t i=0;i<count;i++) {
      if(i%8==0)r=esp_random();
      dst[i]=digits[r&15u]; r>>=4;
    }
    dst[count]='\0';
  }
  static bool clean(const String& s) {
    for(size_t i=0;i<s.length();i++){ unsigned char c=s[i]; if(c<32||c==127)return false; }
    return true;
  }
  void stop(Event e) {
    http_.stop();
    WiFi.softAPdisconnect(true);
    WiFi.mode((prior_==WIFI_STA||prior_==WIFI_AP_STA)?WIFI_STA:WIFI_OFF);
    nonce_="";
    explicit_erase(pass_,sizeof(pass_));
    explicit_erase(ssid_,sizeof(ssid_));
    running_=false; toStop_=Event::None; event_=e;
    callback_=nullptr; context_=nullptr;
  }
  bool allow() {
    auto& c=http_.client();
    const auto peer=c.remoteIP();
    const String host=http_.hostHeader();
    if (!running_ || c.localIP()!=address() || peer[0]!=192 || peer[1]!=168 || peer[2]!=4 ||
        peer[3]<2 || peer[3]>254 || (host!="192.168.4.1" && host!="192.168.4.1:80")) {
      reply(403,"Setup access denied.");
      return false;
    }
    return true;
  }
  bool csrf() {
    if (!allow()) return false;
    String received=http_.arg("csrf");
    if(nonce_.length()!=32 || received.length()!=32) {reply(403,"Invalid setup session.");return false;}
    unsigned diff=0;
    for(size_t i=0;i<32;i++)diff|=uint8_t(received[i])^uint8_t(nonce_[i]);
    if(diff){reply(403,"Invalid setup session.");return false;}
    return true;
  }
  void commonHeaders() {
    http_.sendHeader("Cache-Control","no-store");
    http_.sendHeader("X-Content-Type-Options","nosniff");
    http_.sendHeader("X-Frame-Options","DENY");
    http_.sendHeader("Referrer-Policy","no-referrer");
    http_.sendHeader("Content-Security-Policy","default-src 'none'; style-src 'unsafe-inline'; form-action 'self'; base-uri 'none'; frame-ancestors 'none'");
  }
  void reply(int code,const char* words) {
    commonHeaders();
    String html="<!doctype html><meta name=viewport content='width=device-width'><title>Maylo setup</title>"
      "<body style='font:16px system-ui;background:#0b1517;color:#eef9f5;padding:28px'><h1>Maylo Setup</h1><p>";
    html+=words;
    if(code>=400)html+="</p><a style='color:#6de4c0' href='/'>Return to setup</a>";
    html+="</body>";
    http_.send(code,"text/html; charset=utf-8",html);
  }
  void processCancel() {
    if(!csrf())return;
    reply(200,"Setup cancelled. You can reconnect to your usual Wi-Fi now.");
    pendingAt_=millis(); toStop_=Event::Cancelled;
  }
  void processSave() {
    if(!csrf())return;
    if (!callback_ || http_.args()>34) {reply(400,"Invalid setup request.");return;}
    Changes change;
    change.primary={http_.arg("ssid"),http_.arg("pass"),http_.arg("open")=="1"};
    change.backup={http_.arg("ssid2"),http_.arg("pass2"),http_.arg("open2")=="1"};
    change.clearBackup=http_.arg("clear2")=="1";
    bool extrasChanged=false;
    for(unsigned i=0;i<3;i++){
      String n=String(i+3);
      auto& slot=change.extra[i];
      slot={http_.arg("ssid"+n),http_.arg("pass"+n),http_.arg("open"+n)=="1"};
      change.clearExtra[i]=http_.arg("clear"+n)=="1";
      if(!validNetwork(slot)||(change.clearExtra[i]&&slot.ssid.length())){reply(400,"Check the additional Wi-Fi profiles.");return;}
      extrasChanged|=slot.ssid.length()||change.clearExtra[i];
    }
    change.healthEnabled=http_.arg("health")=="1";
    change.providerMask = (http_.arg("gemini")=="1"?1:0) |
                          (http_.arg("claude")=="1"?2:0) |
                          (http_.arg("openai")=="1"?4:0);
#if defined(MAYLO_ENABLE_VOICE) && MAYLO_ENABLE_VOICE
    change.voiceEnabled=http_.arg("voice")=="1";
#else
    change.voiceEnabled=voiceEnabled_;
#endif
    if(!change.providerMask){reply(400,"Choose at least one provider.");return;}
    constexpr const char* timingKeys[]={"dwell_g","dwell_c","dwell_o","dwell_all"};
    bool timingsChanged=false;
    for(size_t i=0;i<4;i++){
      const String v=http_.arg(timingKeys[i]);
      if(!v.length()||v.length()>2){reply(400,"Each face needs a wait time from 3 to 60 seconds.");return;}
      unsigned sec=0;
      for(size_t k=0;k<v.length();k++){
        const char c=v[k];
        if(c<'0'||c>'9'){reply(400,"Each face needs a whole number of seconds.");return;}
        sec=sec*10+(c-'0');
      }
      if(sec<3||sec>60){reply(400,"Each face needs a wait time from 3 to 60 seconds.");return;}
      change.dwellSec[i]=uint16_t(sec);
      timingsChanged|=dwellSec_[i]!=sec;
    }
    change.relayHost=http_.arg("relay");
    change.relayToken=http_.arg("token");
    const auto rawPort=http_.arg("port");
    if(rawPort.length()){
      if(rawPort.length()>5){reply(400,"Relay port must be from 1024 to 65535.");return;}
      uint32_t port=0;
      for(size_t i=0;i<rawPort.length();i++){
        char c=rawPort[i];
        if(c<'0'||c>'9'){reply(400,"Relay port must be from 1024 to 65535.");return;}
        port=port*10+(c-'0');
      }
      if(port<1024||port>65535){reply(400,"Relay port must be from 1024 to 65535.");return;}
      change.relayPort=static_cast<uint16_t>(port);
    }
    if(!validNetwork(change.primary)||!validNetwork(change.backup)||(change.clearBackup&&change.backup.ssid.length())){
      reply(400,"Check network names, passwords, and backup options. A new network needs its password unless marked open.");return;
    }
    if(change.relayHost.length()&&!validRelayHost(change.relayHost)){
      reply(400,"Use the relay computer's private IPv4 address.");return;
    }
    if(change.relayToken.length()&&!validToken(change.relayToken)){
      reply(400,"The local relay token must contain 24–96 letters, digits, underscores, or dashes.");return;
    }
    if(!extrasChanged&&change.healthEnabled==healthEnabled_&&!change.primary.ssid.length()&&!change.backup.ssid.length()&&!change.clearBackup&&
       !change.relayHost.length()&&!change.relayPort&&!change.relayToken.length()&&change.providerMask==providerMask_&&change.voiceEnabled==voiceEnabled_&&!timingsChanged){
      reply(400,"No changes were provided. Blank fields retain saved settings.");return;
    }
    if(!callback_(change,context_)){reply(400,"Could not save. Check that the combined Wi-Fi and relay settings are complete.");return;}
    providerMask_=change.providerMask;voiceEnabled_=change.voiceEnabled;
    for(size_t i=0;i<4;i++)dwellSec_[i]=change.dwellSec[i];
    reply(200,"Settings saved. Maylo will leave setup mode now. Reconnect your phone to its usual Wi-Fi.");
    pendingAt_=millis(); toStop_=Event::Saved;
  }
  void providerToggle(String& html,const char* key,const char* label,const char* color,uint8_t bit) const {
    html += "<label class='pick "; html += color; html += "'>";
    html += label; html += "<input type=checkbox name='"; html += key; html += "' value=1";
    if(providerMask_&bit) html += " checked";
    html += "></label>";
  }
  void dwellInput(String& html,const char* key,const char* label,uint16_t seconds) const {
    html += "<label class=duration>"; html += label; html += "<span><input name='";
    html += key; html += "' type=number min=3 max=60 step=1 inputmode=numeric required value=";
    html += String(seconds); html += ">seconds</span></label>";
  }
  void page() {
    commonHeaders();
    String html;
    html.reserve(8700);
    html += F(R"HTML(<!doctype html><html lang=en><meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1"><title>Maylo · Setup</title><style>
*{box-sizing:border-box}body{margin:0;background:#081211;color:#e9faf2;font:15px system-ui,sans-serif;line-height:1.45}main{width:min(100% - 32px,650px);margin:28px auto 46px}header{padding:20px 23px;background:radial-gradient(ellipse at 85% 0%,#194d47,#112623 58%);border:1px solid #32544d;border-radius:22px}h1{font-size:31px;letter-spacing:-.06em;margin:5px 0}h2{font-size:16px;margin:0 0 10px}p{color:#a9c5bc;margin:5px 0 14px}.tag{font-size:11px;font-weight:750;letter-spacing:.15em;color:#85f4cf}section,details{padding:16px 20px;margin-top:12px;border-radius:18px;background:#0e201d;border:1px solid #27413c}summary{font-weight:700;cursor:pointer}label{display:block;margin-top:11px;font-size:13px;color:#c9e3da}input:not([type=checkbox]):not([type=hidden]){display:block;width:100%;margin-top:5px;border:1px solid #406058;background:#0a1715;color:#f1fff9;padding:11px 13px;border-radius:10px;font:16px system-ui}input:focus,button:focus,a:focus{outline:2px solid #79e8bc;outline-offset:3px}button{border:0;padding:12px 17px;border-radius:999px;font-weight:800;font-size:14px;cursor:pointer}.save{color:#062518;background:#89efc5}.cancel{color:#c5ded6;background:#192b29}.actions{display:flex;gap:8px;margin:15px 0}.cards{display:grid;gap:7px}.cards a{display:block;padding:11px;border:1px solid #34504a;color:#ddf6ef;border-radius:10px;text-decoration:none}.cards span{display:block;color:#a9c5bc;font-size:12px;margin-top:2px}.g{border-left:4px solid #91b3fc!important}.c{border-left:4px solid #f0a584!important}.o{border-left:4px solid #83eac1!important}small{color:#a9c5bc}.picker{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:8px}.pick{display:flex;align-items:center;justify-content:space-between;gap:4px;margin:0;padding:10px;background:#102925;border:1px solid #3a6157;border-radius:10px;font-weight:700}.pick input{accent-color:#89efc5;width:16px;height:16px;flex:none}.pick:has(input:checked){background:#16382f}.durations{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:8px;margin-top:10px}.duration{margin:0;padding:10px;border:1px solid #37564e;border-radius:10px;background:#0a1916;font-weight:700}.duration span{display:flex;align-items:center;gap:7px;font-size:12px;color:#a9c5bc}.duration input[type=number]{width:64px;padding:8px;margin-top:5px}@media(max-width:370px){.picker{grid-template-columns:1fr}}
</style><main><header><span class=tag>LOCAL DEVICE SETUP</span><h1>Maylo Quota Dial</h1><p>Connect the dial to your Wi-Fi and private quota relay. Empty fields keep the existing settings.</p></header><form action=/save method=post autocomplete=off><input type=hidden name=csrf value=")HTML");
    html += nonce_;
    html += F(R"HTML("><section><h2>01 · Trusted Wi-Fi</h2><p>Use 2.4 GHz. Only this network may contact the private LAN relay. Add travel or mobile networks below without changing this slot.</p><label>Network name<input name=ssid maxlength=32 placeholder="Keep saved network" autocomplete=off></label><label>Password<input name=pass type=password maxlength=64 autocomplete=new-password placeholder="No saved password shown"></label><label><input type=checkbox name=open value=1> New network is open</label></section><details><summary>02 · Backup Wi-Fi · optional</summary><label>Backup network name<input name=ssid2 maxlength=32 placeholder="Keep saved backup" autocomplete=off></label><label>Backup password<input name=pass2 type=password maxlength=64 autocomplete=new-password></label><label><input type=checkbox name=open2 value=1> New backup network is open</label><label><input type=checkbox name=clear2 value=1> Remove saved backup network</label></details>)HTML");
    for(unsigned i=3;i<=5;i++){
      const String n(i);
      html+="<details><summary>Wi-Fi profile "+n+" · "+((savedSlots_&(1u<<(i-1)))?"saved":"empty")+"</summary>";
      html+="<label>Network name<input name=ssid"+n+" maxlength=32 autocomplete=off placeholder=\"Keep saved network\"></label>";
      html+="<label>Password<input name=pass"+n+" type=password maxlength=64 autocomplete=new-password></label>";
      html+="<label><input type=checkbox name=open"+n+" value=1> New network is open</label>";
      html+="<label><input type=checkbox name=clear"+n+" value=1> Remove this profile</label></details>";
    }
    html+=F(R"HTML(<details><summary>03 · Private quota relay</summary><p>These settings connect only to your relay on your trusted LAN.</p><label>Relay IPv4 address<input name=relay maxlength=15 inputmode=decimal placeholder="Keep saved address" autocomplete=off></label><label>Relay port<input name=port maxlength=5 inputmode=numeric placeholder="Keep saved port" autocomplete=off></label><label>Local relay access token<input name=token type=password maxlength=96 autocomplete=new-password placeholder="Keep saved token"></label></details><section><h2>04 · Providers on the dial</h2><p>Choose at least one. The combined overview appears when two or more are selected.</p><div class=picker>)HTML");
    providerToggle(html,"gemini","Gemini","g",1);
    providerToggle(html,"claude","Claude","c",2);
    providerToggle(html,"openai","OpenAI","o",4);
    html+="</div><label><input type=checkbox name=health value=1";
    if(healthEnabled_)html+=" checked";
    html+="> Show server health on the dial</label></section>";
    html += F(R"HTML(<details><summary>05 · Time on each face</summary><p>Choose 3 to 60 seconds per face. Hidden faces keep their timings.</p><div class=durations>)HTML");
#if defined(MAYLO_ENABLE_VOICE) && MAYLO_ENABLE_VOICE
    html += "<fieldset><legend>Offline voice / Ses</legend><label class='choice'><input type='checkbox' name='voice' value='1'";
    if(voiceEnabled_)html += " checked";
    html += "> Recognize provider names on-device</label><p>Local microphone recognition. No audio uploaded or saved. The selected face stays for 20 seconds.</p></fieldset>";
#endif
    dwellInput(html,"dwell_g","Gemini",dwellSec_[0]);
    dwellInput(html,"dwell_c","Claude",dwellSec_[1]);
    dwellInput(html,"dwell_o","OpenAI",dwellSec_[2]);
    dwellInput(html,"dwell_all","Overview",dwellSec_[3]);
    html += F(R"HTML(</div></details><div class=actions><button class=save type=submit>Save settings</button></div></form><form action=/cancel method=post><input type=hidden name=csrf value=")HTML");
    html += nonce_;
    html += F(R"HTML("><button class=cancel type=submit>Exit without saving</button></form><section><h2>Provider connections</h2><p>Set these up in the official services on an internet-connected device, not in this portal. No provider login or API key belongs here.</p><div class=cards>
<a class=g href="https://one.google.com/about/google-ai-plans/" target=_blank rel="noopener noreferrer">Gemini · Google AI Ultra<span>Check your Google AI plan; data source is set by your relay.</span></a>
<a class=c href="https://claude.ai/settings/usage" target=_blank rel="noopener noreferrer">Claude · Usage settings<span>Manage Claude usage in your account</span></a>
<a class=o href="https://chatgpt.com/codex/settings/usage" target=_blank rel="noopener noreferrer">OpenAI · Codex usage<span>Check remaining allowance in your ChatGPT account</span></a></div></section><p><small>This setup network closes after five minutes. Do not share the password shown on the dial.</small></p></main></html>)HTML");
    http_.send(200,"text/html; charset=utf-8",html);
  }
};
