#include <ArduinoJson.h>
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <Preferences.h>

#ifndef MAYLO_SPI_LCD
#define MAYLO_SPI_LCD 0
#endif
#if MAYLO_SPI_LCD
#include <Arduino_GFX_Library.h>
// Example for an external 3.3 V SPI ILI9341 on a classic ESP32 DevKit.
// Use your own pin map; never apply this to an integrated display blindly.
Arduino_ESP32SPI bus(27, 5, 18, 23, GFX_NOT_DEFINED);
Arduino_ILI9341 lcd(&bus, 26, 1);
#endif

struct Config {
 char ssid[33]{},password[65]{},relay[16]{},token[97]{},viewer[65]{};
 uint16_t port=0;
};
Config cfg;
WebServer web(80);
String line, lastReading;
bool overflow=false,configured=false,up=false;
uint32_t nextPoll=0,received=0;
const char* keys[]={"gemini","claude","openai"};

bool privateIP(IPAddress ip){
 return ip[0]==10||(ip[0]==172&&ip[1]>=16&&ip[1]<=31)||(ip[0]==192&&ip[1]==168);
}
bool safeText(const char* p,size_t lo,size_t hi){
 size_t n=strlen(p);
 if(n<lo||n>hi)return false;
 for(;*p;p++)if((uint8_t)*p<32||(uint8_t)*p==127)return false;
 return true;
}
bool bearer(const char* p){
 if(!safeText(p,24,96))return false;
 for(;*p;p++)if(!isalnum((uint8_t)*p)&&*p!='-'&&*p!='_')return false;
 return true;
}
bool valid(const Config& c){
 IPAddress addr;
 auto plen=strlen(c.password);
 return safeText(c.ssid,1,32)&&(plen==0||(plen>=8&&plen<=64))&&
  addr.fromString(c.relay)&&privateIP(addr)&&c.port>=1024&&bearer(c.token)&&
  safeText(c.viewer,12,64)&&strcmp(c.viewer,c.token)!=0;
}
void load(){
 Preferences p;
 if(p.begin("maylo-portable",true)){
  if(p.getBytesLength("settings")==sizeof cfg&&p.getBytes("settings",&cfg,sizeof cfg)==sizeof cfg){
   cfg.ssid[32]=cfg.password[64]=cfg.relay[15]=cfg.token[96]=cfg.viewer[64]=0;configured=valid(cfg);
  }
  p.end();
 }
}
bool save(JsonObjectConst j){
 Config c;
 const char* args[]={j["ssid"]|"",j["pass"]|"",j["relay"]|"",j["token"]|"",j["viewer"]|""};
 char* fields[]={c.ssid,c.password,c.relay,c.token,c.viewer};
 const size_t limits[]={32,64,15,96,64};
 for(unsigned i=0;i<5;i++){if(strlen(args[i])>limits[i])return false;strcpy(fields[i],args[i]);}
 int port=j["port"]|8776;
 if(port<1024||port>65535)return false;
 c.port=uint16_t(port);
 if(!valid(c))return false;
 Preferences p;
 if(!p.begin("maylo-portable",false))return false;
 bool result=p.putBytes("settings",&c,sizeof c)==sizeof c;
 p.end();return result;
}
void serial(){
 while(Serial.available()){
  char c=char(Serial.read());
  if(c=='\r')continue;
  if(c!='\n'){if(line.length()<768&&!overflow)line+=c;else overflow=true;continue;}
  if(!overflow&&line=="status"){
   Serial.printf("Maylo Portable / %s / %s\n",configured?"configured":"setup needed",up?"connected":"offline");
   if(up)Serial.println(WiFi.localIP());
  }else if(!overflow){
   JsonDocument j;
   if(!deserializeJson(j,line)&&j["setup"]==true&&save(j.as<JsonObjectConst>())){
    Serial.println("settings saved");Serial.flush();delay(200);ESP.restart();
   }else Serial.println("invalid setup");
  }
  overflow=false;line="";
 }
}
bool readValues(JsonDocument& doc){
 const bool ok=lastReading.length()&&millis()-received<120000&&!deserializeJson(doc,lastReading);
 if(!ok)doc.clear();
 return ok;
}
String pct(JsonVariantConst v){
 if(v.is<int>()&&v.as<int>()>=0&&v.as<int>()<=100)return String(v.as<int>())+"%";
 return "—";
}
void render(){
 auto my=WiFi.localIP();
 IPAddress peer=web.client().remoteIP();
 const uint32_t mask=uint32_t(WiFi.subnetMask());
 const String host=web.hostHeader();
 if((host!=my.toString()&&host!=my.toString()+":80")||!mask||
    (uint32_t(my)&mask)!=(uint32_t(peer)&mask)){
  web.send(403,"text/plain","Connect to the printed IP address from this LAN.");return;
 }
 if(!web.authenticate("maylo",cfg.viewer)){web.requestAuthentication();return;}
 JsonDocument d;
 bool live=readValues(d), demo=d["demo"]==true;
 String page;
 page.reserve(2400);
 page=F("<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'><meta http-equiv=refresh content=30><title>Maylo Quota Dial</title><style>body{margin:2.5rem auto;padding:0 1rem;max-width:42rem;background:#09141c;color:#e7fbff;font:16px system-ui}h1{letter-spacing:-.06em;font-size:2.7rem}section{border:1px solid #39525b;border-radius:1rem;padding:1rem;margin:.6rem 0;background:#132631}strong{font-size:1.5rem;color:#93f0cb}small{color:#a8c7ce}</style><h1>Maylo Quota Dial</h1><small>");
 page+=live?(demo?"Demo values":"Authenticated relay"):"No fresh relay data";
 page+="</small>";
 const char* names[]={"Gemini","Claude","OpenAI"};
 for(unsigned i=0;i<3;i++)page+="<section>"+String(names[i])+"<br><strong>"+pct(d[keys[i]]["first"]["remaining"])+"</strong> &nbsp; "+pct(d[keys[i]]["second"]["remaining"])+"</section>";
 auto h=d["server"].as<JsonObjectConst>();
 if(!h.isNull()){
  page+="<section>Server health<br>";
  page+="CPU "+pct(h["cpuPct"])+" &middot; RAM "+pct(h["ramPct"])+" &middot; Disk "+pct(h["diskPct"])+"</section>";
 }
 web.sendHeader("Cache-Control","no-store");web.send(200,"text/html; charset=utf-8",page);
}
void drawLCD(){
#if MAYLO_SPI_LCD
 JsonDocument d;bool live=readValues(d);
 lcd.fillScreen(0x08a3);lcd.setCursor(16,20);lcd.setTextSize(2);lcd.setTextColor(0xffff);
 lcd.println("MAYLO QUOTA DIAL");
 lcd.setTextSize(1);lcd.setCursor(16,44);
 lcd.println(live?(d["demo"]==true?"DEMO / MOCK DATA":"TRUSTED LAN RELAY"):(up?"WAITING FOR RELAY":"WI-FI OFFLINE"));
 const char* names[]={"Gemini","Claude","OpenAI"};
 lcd.setTextSize(2);
 for(int i=0;i<3;i++){
  lcd.setCursor(16,70+39*i);lcd.print(names[i]);lcd.setCursor(155,70+39*i);
  auto val=pct(d[keys[i]]["first"]["remaining"]);lcd.print(val=="—"?String("--"):val);
 }
 if(up){lcd.setTextSize(1);lcd.setCursor(16,214);lcd.printf("Browser: http://%s",WiFi.localIP().toString().c_str());}
#endif
}
void refresh(){
 IPAddress dest;
 if(!dest.fromString(cfg.relay)||WiFi.SSID()!=cfg.ssid||!*cfg.password)return;
 uint32_t mask=uint32_t(WiFi.subnetMask());
 if(!mask||(uint32_t(dest)&mask)!=(uint32_t(WiFi.localIP())&mask))return;
 WiFiClient client;HTTPClient http;
 if(!http.begin(client,"http://"+String(cfg.relay)+":"+String(cfg.port)+"/v1/quota"))return;
 http.setConnectTimeout(1800);http.setTimeout(1800);
 http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
 http.addHeader("Authorization",String("Bearer ")+cfg.token);
 if(http.GET()==200&&http.getSize()>0&&http.getSize()<=2400){
  String payload=http.getString();JsonDocument d;
  if(payload.length()<=2400&&!deserializeJson(d,payload)&&d["version"]==1){
   lastReading=payload;received=millis();
  }
 }
 http.end();
}
void setup(){
 Serial.begin(115200);load();
#if MAYLO_SPI_LCD
 lcd.begin();
#endif
 drawLCD();
 if(!configured){Serial.println("Maylo Portable / setup needed");return;}
 WiFi.mode(WIFI_STA); WiFi.persistent(false); WiFi.setAutoReconnect(true);
 WiFi.begin(cfg.ssid,cfg.password);
 web.on("/",HTTP_GET,render);
}
void loop(){
 serial();
 if(!configured){delay(10);return;}
 bool connected=WiFi.status()==WL_CONNECTED;
 if(connected!=up){
  up=connected;nextPoll=0;
  if(up){web.begin();Serial.print("Dashboard: http://");Serial.println(WiFi.localIP());}
  else{web.stop();lastReading="";}
  drawLCD();
 }
 if(up){
  web.handleClient();
  if(int32_t(millis()-nextPoll)>=0){refresh();drawLCD();nextPoll=millis()+30000;}
 }
 delay(5);
}
