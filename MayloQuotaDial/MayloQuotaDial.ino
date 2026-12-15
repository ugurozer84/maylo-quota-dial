#include <Arduino_GFX_Library.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <time.h>
#include <Preferences.h>
#include <Wire.h>
#include <esp_heap_caps.h>
#include "Dial.h"
#include "TouchGesture.h"
#include "QuickPanel.h"
#include "WiFiPanel.h"
#include "SetupPortal.h"
#include "DeferredVoice.h"
#include "VoicePriority.h"
#include "BootSplash.h"
#include "IdlePower.h"
#include <atomic>
#include "DFR1221NativeInit.h"
#include <driver/spi_master.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_io_spi.h>
#include <freertos/semphr.h>
#include <freertos/queue.h>

constexpr int BACKLIGHT=15, TOUCH_RESET=40, TOUCH_IRQ=41;
// Native ESP-IDF QSPI implementation mirrors DFRobot's ST77916 panel transport:
// 32-bit 0x02xxxxxx commands, 0x32/0x2C color writes, internal DMA strips,
// and explicitly byte-swapped RGB565, as in its LVGL config.
class QuotaCanvas : public Arduino_Canvas {
 esp_lcd_panel_io_handle_t io=nullptr;
 SemaphoreHandle_t done=nullptr;
 uint16_t* dma=nullptr;
 uint8_t* radiusMap=nullptr;
 uint16_t* spareFrame=nullptr;
 uint16_t* slideFrames[2]={nullptr,nullptr};
 QueueHandle_t frameQueue=nullptr;
 SemaphoreHandle_t frameFree=nullptr;
 volatile uint32_t transferUs=0;
 static void transferTask(void* context){
  auto* self=static_cast<QuotaCanvas*>(context);
  for(;;){
   const uint16_t* pixels=nullptr;
   if(xQueueReceive(self->frameQueue,&pixels,portMAX_DELAY)==pdTRUE){
    uint32_t started=micros();
    self->transfer(pixels);
    self->transferUs=micros()-started;
    xSemaphoreGive(self->frameFree);
   }
  }
 }
 static constexpr int ROWS=72;
 static bool colorDone(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t*,void* user){
  BaseType_t wake=pdFALSE;
  xSemaphoreGiveFromISR(static_cast<SemaphoreHandle_t>(user),&wake);
  return wake==pdTRUE;
 }
 bool param(uint8_t cmd,const void* data,size_t n){
  return esp_lcd_panel_io_tx_param(io,(0x02000000|(int(cmd)<<8)),data,n)==ESP_OK;
 }
 public:
 QuotaCanvas():Arduino_Canvas(360,360,nullptr){}
 bool begin(int32_t speed=40000000) override {
  spi_bus_config_t buscfg{};
  buscfg.sclk_io_num=9;buscfg.data0_io_num=11;buscfg.data1_io_num=12;buscfg.data2_io_num=13;buscfg.data3_io_num=14;
  buscfg.data4_io_num=buscfg.data5_io_num=buscfg.data6_io_num=buscfg.data7_io_num=-1;
  buscfg.max_transfer_sz=360*ROWS*2;
  if(spi_bus_initialize(SPI2_HOST,&buscfg,SPI_DMA_CH_AUTO)!=ESP_OK){Serial.println("DFR1221 bus init failed");return false;}
  done=xSemaphoreCreateBinary();if(!done)return false;
  esp_lcd_panel_io_spi_config_t cfg{};
  cfg.cs_gpio_num=10;cfg.dc_gpio_num=-1;cfg.spi_mode=0;cfg.pclk_hz=speed;cfg.trans_queue_depth=2;
  cfg.lcd_cmd_bits=32;cfg.lcd_param_bits=8;cfg.flags.quad_mode=1;cfg.on_color_trans_done=colorDone;cfg.user_ctx=done;
  if(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST,&cfg,&io)!=ESP_OK){Serial.println("DFR1221 IO init failed");return false;}
  pinMode(47,OUTPUT);digitalWrite(47,LOW);delay(10);digitalWrite(47,HIGH);delay(120);
  uint8_t mad=0,col=0x55;
  if(!param(0x36,&mad,1)||!param(0x3a,&col,1))return false;
  for(const auto& cmd:dfr1221NativeInit){if(!param(cmd.cmd,cmd.data,cmd.count)){Serial.println("DFR1221 vendor init failed");return false;}if(cmd.waitMs)delay(cmd.waitMs);}
  if(!param(0x21,nullptr,0)||!param(0x29,nullptr,0))return false;
  _framebuffer=static_cast<uint16_t*>(heap_caps_aligned_alloc(16,360u*360u*2u,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
  dma=static_cast<uint16_t*>(heap_caps_aligned_alloc(16,360u*ROWS*2u,MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA|MALLOC_CAP_8BIT));
  radiusMap=static_cast<uint8_t*>(heap_caps_malloc(360u*360u,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
  if(!radiusMap) return false;
  for(int y=0;y<360;y++)for(int x=0;x<360;x++){
   int dx=x-180,dy=y-180;float r=sqrtf(float(dx*dx+dy*dy));
   radiusMap[y*360+x]=r<=178.f?uint8_t(r):255;
  }
  if(!_framebuffer||!dma)return false;
  spareFrame=static_cast<uint16_t*>(heap_caps_aligned_alloc(16,360u*360u*2u,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
  frameQueue=xQueueCreate(1,sizeof(uint16_t*));frameFree=xSemaphoreCreateBinary();
  if(spareFrame&&frameQueue&&frameFree&&xTaskCreatePinnedToCore(transferTask,"dial-lcd",4096,this,2,nullptr,0)==pdPASS){
   xSemaphoreGive(frameFree);
  }else{
   // Preserve a safe synchronous mode if the second buffer or worker is unavailable.
   if(spareFrame){free(spareFrame);spareFrame=nullptr;}
   if(frameQueue){vQueueDelete(frameQueue);frameQueue=nullptr;}
   if(frameFree){vSemaphoreDelete(frameFree);frameFree=nullptr;}
  }
  for(auto& ptr:slideFrames)ptr=static_cast<uint16_t*>(heap_caps_aligned_alloc(16,360u*360u*2u,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
  return true;
 }
 bool slideReady()const{return slideFrames[0]&&slideFrames[1];}
 void captureSlide(int index){if(slideReady()&&index>=0&&index<2)memcpy(slideFrames[index],_framebuffer,360u*360u*2u);}
 void slideFrame(unsigned distance,int direction){
  if(!slideReady())return;
  int dx=min(360u,distance);
  for(int y=0;y<360;y++){
   uint16_t* out=_framebuffer+y*360;
   const uint16_t* a=slideFrames[0]+y*360;
   const uint16_t* b=slideFrames[1]+y*360;
   if(direction>0){
    memcpy(out,a+dx,(360-dx)*sizeof(uint16_t));
    memcpy(out+360-dx,b,dx*sizeof(uint16_t));
   }else{
    memcpy(out,b+360-dx,dx*sizeof(uint16_t));
    memcpy(out+dx,a,(360-dx)*sizeof(uint16_t));
   }
  }
 }
 // One pass across PSRAM instead of dozens of overlapping filled circles.
 void radialBackground(uint32_t edge,uint32_t inner,float alpha){
  uint16_t pal[256]{};
  for(int r=0;r<=178;r++)pal[r]=Dial::c565(Dial::mix(0,Dial::mix(edge,inner,(180-r)/190.f),alpha));
  for(int i=0;i<360*360;i++)_framebuffer[i]=pal[radiusMap[i]];
 }
 void flush(bool force_flush=false) override {
  if(!_framebuffer||!dma||!io||!done)return;
  if(!frameQueue||!spareFrame||!frameFree){
   uint32_t started=micros();transfer(_framebuffer);transferUs=micros()-started;return;
  }
  if(xSemaphoreTake(frameFree,pdMS_TO_TICKS(1000))!=pdTRUE){Serial.println("DFR1221 frame transfer wait timeout");return;}
  // The previous transfer completed before the buffer becomes drawable again.
  uint16_t* finished=_framebuffer;
  _framebuffer=spareFrame;spareFrame=finished;
  const uint16_t* submitted=finished;
  if(xQueueSend(frameQueue,&submitted,0)!=pdTRUE){
   uint16_t* nextDraw=_framebuffer;_framebuffer=finished;spareFrame=nextDraw;xSemaphoreGive(frameFree);
   Serial.println("DFR1221 frame queue failed");return;
  }
 }
 uint32_t lastTransferUs()const{return transferUs;}
 bool asyncTransfer()const{return frameQueue&&spareFrame&&frameFree;}
 private:
 void transfer(const uint16_t* framebuffer){
  if(!framebuffer||!dma||!io||!done)return;
  const uint8_t coladdr[4]={0,0,1,0x67};
  for(int y=0;y<360;y+=ROWS){
   int h=min(ROWS,360-y),end=y+h-1;
   uint8_t rowaddr[4]={uint8_t(y>>8),uint8_t(y),uint8_t(end>>8),uint8_t(end)};
   if(!param(0x2A,coladdr,4)||!param(0x2B,rowaddr,4))return;
   const uint16_t* orig=framebuffer+y*360;
   for(int i=0;i<360*h;i++)dma[i]=__builtin_bswap16(orig[i]);
   xSemaphoreTake(done,0);
   if(esp_lcd_panel_io_tx_color(io,0x32002C00,dma,360u*h*2u)!=ESP_OK)return;
   if(xSemaphoreTake(done,pdMS_TO_TICKS(1000))!=pdTRUE){Serial.println("DFR1221 DMA timeout");return;}
  }
 }
};
QuotaCanvas scene;
SemaphoreHandle_t dataLock;
Preferences prefs;
MayloSetupPortal portal;
std::atomic<bool> setupRequested{false}, workerQuiescent{false};
bool workerStarted=false, portalStarting=false, holdBeforeSetup=false;
uint8_t providerMask=7;
#if defined(MAYLO_VOICE_DEFAULT) && MAYLO_VOICE_DEFAULT
bool voiceEnabled=true;
#else
bool voiceEnabled=false;
#endif
uint32_t voiceUntil=0,voiceHits=0;
int voiceLastFace=-1;
DeferredVoice voiceStartup;
VoicePriority voicePriority;
bool renderedFirstFace=false;
bool bootSplashActive=false;
uint32_t bootSplashUntil=0;
IdlePower idlePower;
bool wakeConsumed=false;
bool quickOpen=false,quickSaveFailed=false,pickerOpen=false,serverPanel=false;
std::atomic<bool> refreshRelay{false};
uint32_t refreshTappedAt=0,serverPanelSince=0;
constexpr unsigned serverSlideMs=420;
uint32_t pickerOpens=0,pickerSelections=0;
uint32_t quickOpens=0, quickVoiceToggles=0, lastQuickDraw=0, quickRestartAt=0;

uint16_t dwellSec[4]={5,5,5,8};
#ifndef MAYLO_HEALTH_DEFAULT
#define MAYLO_HEALTH_DEFAULT false
#endif
#ifndef MAYLO_HEALTH_LABEL
#define MAYLO_HEALTH_LABEL "SERVER HEALTH"
#endif
bool healthEnabled=false;
unsigned nextEnabledFace(unsigned from,int dir){return Dial::nextFace(from,dir,providerMask,healthEnabled);}
unsigned faceDwell(unsigned face){return unsigned(dwellSec[face<4?face:3])*1000u;}
uint32_t portalStartTime=0, lastSetupDraw=0;
uint32_t portalOpens=0;
struct ServerHealth { int cpu=-1,ram=-1,disk=-1,site=-1; uint8_t status=0; uint64_t updated=0; uint32_t uptime=0; bool hasUptime=false; };
struct Snapshot { Dial::Reading readings[3]; ServerHealth server; uint32_t received=0; bool fetched=false,demo=false; } latest;
String ssid, password, ssid2, password2, settingsLine;
String wifiSsid[5],wifiPass[5];
std::atomic<unsigned> wifiSlot{0},requestedSlot{0};
uint8_t wifiSavedMask(){
 uint8_t m=0;for(unsigned i=0;i<5;i++)if(wifiSsid[i].length())m|=1u<<i;
 return m;
}
IPAddress relay;
uint16_t relayPort=8776;
char token[97]="";
std::atomic<unsigned> quotaRoute{0};
bool configured=false, runningDisplay=false, overlong=false, paused=false, restartQueued=false;
unsigned shownSince=0, lastFrame=0, current=0;
TouchGesture gesture;
bool settledStart=false, slideActive=false, slidePrepared=false;
unsigned slideStarted=0, slideTarget=0;
int slideDirection=1;
constexpr unsigned slideDuration=620;
uint32_t swipes=0, locks=0, unlocks=0;
uint32_t drawUs=0,flushUs=0,framePeriodUs=0,prevAnimUs=0;

bool privateIP(IPAddress a){
 return a[0]==10 || (a[0]==172 && a[1]>=16 && a[1]<=31) || (a[0]==192 && a[1]==168);
}
bool tokenOk(const char* s){
 size_t n=strlen(s);if(n<24 || n>96)return false;
 for(size_t i=0;i<n;i++)if(!isalnum((unsigned char)s[i])&&s[i]!='_'&&s[i]!='-')return false;
 return true;
}
bool loadConfig(){
 if(!prefs.begin("quota-dial",true))return false;
 providerMask=prefs.getUChar("providers",7)&7;if(!providerMask)providerMask=7;
 voiceEnabled=prefs.getBool("voice",voiceEnabled);
 for(unsigned i=0;i<4;i++){char key[9];snprintf(key,sizeof key,"dwell%u",i);uint16_t n=prefs.getUShort(key,i==3?8:5);dwellSec[i]=(n>=3&&n<=60)?n:(i==3?8:5);}
 ssid=prefs.getString("ssid","");
 password=prefs.getString("pass","");
 ssid2=prefs.getString("ssid2",""); password2=prefs.getString("pass2","");
 wifiSsid[0]=ssid;wifiPass[0]=password;wifiSsid[1]=ssid2;wifiPass[1]=password2;
 for(unsigned i=2;i<5;i++){
  String n(i+1);
  wifiSsid[i]=prefs.getString(("ssid"+n).c_str(),"");
  wifiPass[i]=prefs.getString(("pass"+n).c_str(),"");
 }
 healthEnabled=prefs.getBool("health",MAYLO_HEALTH_DEFAULT);
 bool parsed=relay.fromString(prefs.getString("relay",""));
 relayPort=prefs.getUShort("port",8776);
 String t=prefs.getString("token","");
 prefs.end();
 if(tokenOk(t.c_str()))snprintf(token,sizeof token,"%s",t.c_str());
 return parsed&&privateIP(relay)&&!ssid.isEmpty()&&relayPort>0&&token[0];
}
void setupSerial(){
 while(Serial.available()){
  char c=char(Serial.read());
  if(c=='\r')continue;
  if(c!='\n'){
   if(settingsLine.length()<768 && !overlong) settingsLine+=c;
   else {settingsLine="";overlong=true;}
   continue;
  }
  if(overlong){overlong=false;Serial.println("configuration too long");continue;}
  if(settingsLine=="status"){
   Serial.printf("Maylo Quota Dial / %s / display %s / display ID DFR1221\n",
   configured?"configured":"demo",runningDisplay?"canvas initialized":"canvas unavailable");
   Serial.printf("WiFi: %s / backup %s / data %s\n", WiFi.status()==WL_CONNECTED?"connected":"offline",ssid2.length()?"saved":"not saved",latest.fetched?"received":"waiting");
   Serial.printf("WiFi profiles: %u saved / slot %u active\n",__builtin_popcount(wifiSavedMask()),WiFi.status()==WL_CONNECTED?wifiSlot.load():0);
   if(dataLock&&xSemaphoreTake(dataLock,pdMS_TO_TICKS(30))==pdTRUE){Serial.printf("Server face: %s / status %u / timestamp %s\n",healthEnabled?"enabled":"disabled",latest.server.status,latest.server.updated>=1700000000?"received":"missing");xSemaphoreGive(dataLock);}
   Serial.printf("Data route: %s\n",quotaRoute.load()==1?"LAN":"waiting");
   Serial.printf("Animation perf: draw %lu us / flush %lu us / period %lu us\n", (unsigned long)drawUs,(unsigned long)flushUs,(unsigned long)framePeriodUs);
   Serial.printf("Pipeline: %s\n",scene.asyncTransfer()?"async double buffer":"synchronous");
   Serial.printf("Touch events: swipe %lu / lock %lu / unlock %lu / %s\n",(unsigned long)swipes,(unsigned long)locks,(unsigned long)unlocks,paused?"locked":"unlocked");
   Serial.printf("Setup: %s / selected providers %u / opens %lu\n",portal.active()?"active":portalStarting?"starting":"inactive",(unsigned)Dial::providerCount(providerMask),(unsigned long)portalOpens);
   Serial.printf("Display power: %s / idle %lu s\n",idlePower.sleeping?"sleeping":"awake",(unsigned long)((millis()-idlePower.lastInteraction)/1000u));
   Serial.printf("WiFi picker: %s / opens %lu / selects %lu\n",pickerOpen?"open":"closed",(unsigned long)pickerOpens,(unsigned long)pickerSelections);
   Serial.printf("Quick settings: %s / opens %lu / microphone changes %lu\n",quickOpen?"open":"closed",(unsigned long)quickOpens,(unsigned long)quickVoiceToggles);
   Serial.printf("Voice scheduling: %s (was UI %u / detect %u)\n",voicePriority.label(),voicePriority.originalUi(),voicePriority.originalDetect());
   Serial.printf("Voice: %s / events %lu / last face %d\n",voiceStartup.label(),(unsigned long)voiceHits,voiceLastFace);
   settingsLine="";continue;
  }
  if(settingsLine=="clear"){
   if(prefs.begin("quota-dial",false)){prefs.clear();prefs.end();Serial.println("settings cleared");restartQueued=true;}
   settingsLine="";continue;
  }
  JsonDocument j;
  bool parsedJson=!deserializeJson(j,settingsLine);
  if(parsedJson&&j["backup"]==true){
   const char* alt=j["ssid"]|"",*pwd=j["pass"]|"";
   bool good=strlen(alt)>0&&strlen(alt)<=32&&strlen(pwd)<=64&&prefs.begin("quota-dial",false);
   if(good){good=prefs.putString("ssid2",alt)>0; if(*pwd)good=(prefs.putString("pass2",pwd)>0)&&good;else if(prefs.isKey("pass2"))good=prefs.remove("pass2")&&good;prefs.end();}
   Serial.println(good?"backup settings saved":"backup settings invalid");
   restartQueued=good;settingsLine="";continue;
  }
  bool valid=parsedJson&&j["setup"]==true;
  const char* network=j["ssid"]|"",*pw=j["pass"]|"",*ip=j["relay"]|"",*t=j["token"]|"";
  int port=j["port"]|8776;IPAddress addr;
  if(valid&&strlen(network)>0&&strlen(network)<=32&&strlen(pw)<=64&&addr.fromString(ip)&&
    privateIP(addr)&&port>0&&port<65536&&tokenOk(t)&&prefs.begin("quota-dial",false)){
   bool ok=prefs.putString("ssid",network)>0;
   if(*pw)ok=(prefs.putString("pass",pw)>0)&&ok;
   else if(prefs.isKey("pass"))ok=prefs.remove("pass")&&ok;
   ok=(prefs.putString("relay",ip)>0)&&ok;
   ok=(prefs.putUShort("port",port)==sizeof(uint16_t))&&ok;
   ok=(prefs.putString("token",t)>0)&&ok;
   prefs.end();Serial.println(ok?"settings saved":"settings not saved");restartQueued=ok;
  }else Serial.println("invalid configuration");
  settingsLine="";
 }
 if(restartQueued){Serial.flush();delay(150);ESP.restart();}
}
bool readTouch(bool& contact,int& x,int& y){
 Wire.beginTransmission(0x15);Wire.write(0x02);
 if(Wire.endTransmission(false)!=0 || Wire.requestFrom(uint8_t(0x15),uint8_t(5))!=5)return false;
 uint8_t n=Wire.read(),xh=Wire.read(),xl=Wire.read(),yh=Wire.read(),yl=Wire.read();
 contact=(n&0x0F)!=0;x=((xh&0x0F)<<8)|xl;y=((yh&0x0F)<<8)|yl;
 if(contact&&(x>=360||y>=360))return false;
 return true;
}
void metric(JsonVariantConst j,Dial::Metric& m){
 m=Dial::Metric{};
 if(j["remaining"].is<int>()){int p=j["remaining"].as<int>();if(p>=0&&p<=100)m.pct=p;}
 const char* label=j["label"]|"";
 size_t k=0;for(;k<sizeof(m.label)-1&&label[k];k++){
  const char c=label[k];if(!isalnum((unsigned char)c)&&c!=' '&&c!='-')break;
  m.label[k]=c;
 }
 m.reset=j["resetIn"]|0u;if(m.reset>32u*86400u)m.reset=0;
}
// Share the exact existing parse/validation for local and authenticated HTTPS reads.
bool quotaFetch(NetworkClient& client,const String& url,const char* auth,unsigned route){
 HTTPClient http;
 if(!http.begin(client,url))return false;
 http.setConnectTimeout(route==2?3500:2500);
 http.setTimeout(route==2?3500:2500);
 http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
 http.addHeader("Authorization",String("Bearer ")+auth);
 bool ok=false;
 if(http.GET()==200&&http.getSize()>0&&http.getSize()<=2400){
  JsonDocument doc;
  const String payload=http.getString();
  if(payload.length()<=2400&&!deserializeJson(doc,payload)&&doc["version"]==1){
   Snapshot snap;const char* names[]={"gemini","claude","openai"};
   bool valid=true;
   for(int i=0;i<3;i++){
    auto item=doc[names[i]].as<JsonObjectConst>();
    if(item.isNull()){valid=false;break;}
    metric(item["first"],snap.readings[i].first);metric(item["second"],snap.readings[i].second);
   }
   if(valid){
    auto sv=doc["server"].as<JsonObjectConst>();
    const char* state=sv["status"]|"";
    auto & sh=snap.server;
    sh.status=!strcmp(state,"ok")?1:!strcmp(state,"degraded")?2:!strcmp(state,"offline")?3:0;
    if(sv["updatedAt"].is<uint64_t>())sh.updated=sv["updatedAt"].as<uint64_t>();
    auto percent=[&](const char* k){
     if(!sv[k].is<float>())return -1;
     const float v=sv[k].as<float>();return v>=0&&v<=100?int(v+0.5f):-1;
    };
    sh.cpu=percent("cpuPct");sh.ram=percent("ramPct");sh.disk=percent("diskPct");
    if(sv["siteUp"].is<bool>())sh.site=sv["siteUp"].as<bool>();
    if(sv["uptimeSec"].is<uint32_t>()){sh.uptime=sv["uptimeSec"].as<uint32_t>();sh.hasUptime=true;}
    snap.received=millis();snap.fetched=true;snap.demo=doc["demo"]==true;
    if(xSemaphoreTake(dataLock,pdMS_TO_TICKS(100))==pdTRUE){latest=snap;xSemaphoreGive(dataLock);quotaRoute.store(route);ok=true;}
   }
  }
 }
 http.end();return ok;
}
bool localRelayReachable(){
 // Avoid sending the LAN credential to another Wi-Fi network with a recycled private address.
 if(password.isEmpty()||WiFi.SSID()!=ssid)return false;
 uint32_t mask=uint32_t(WiFi.subnetMask());
 return mask!=0&&(uint32_t(WiFi.localIP())&mask)==(uint32_t(relay)&mask);
}
void quotaWorker(void*){
 WiFi.mode(WIFI_STA);WiFi.setAutoReconnect(false);WiFi.persistent(false);
 unsigned slot=0,lastGood=0,attempt=0,next=0,lastNtp=0;
 const uint8_t saved=wifiSavedMask();
 bool wasConnected=false,ntpStarted=false;
 auto startSlot=[&](unsigned i){
  slot=i;wifiSlot.store(i+1);WiFi.disconnect(false,false);
  WiFi.begin(wifiSsid[i].c_str(),wifiPass[i].c_str());
  attempt=millis();
 };
 startSlot(slot);
 for(;;){
  if(setupRequested.load()){
   workerQuiescent.store(true);
   while(setupRequested.load())vTaskDelay(pdMS_TO_TICKS(50));
   workerQuiescent.store(false);
   WiFi.mode(WIFI_STA);WiFi.setAutoReconnect(false);WiFi.persistent(false);
   wasConnected=false;next=0;ntpStarted=false;startSlot(lastGood);
  }
  const auto selected=requestedSlot.exchange(0);
  if(selected>=1&&selected<=5&&(saved&(1u<<(selected-1)))){
   if(WiFi.status()!=WL_CONNECTED||slot!=selected-1){
    wasConnected=false;ntpStarted=false;next=0;quotaRoute.store(0);startSlot(selected-1);
    vTaskDelay(pdMS_TO_TICKS(200));
    continue;
   }
  }
  bool connected=WiFi.status()==WL_CONNECTED&&WiFi.SSID()==wifiSsid[slot];
  if(connected&&!wasConnected){lastGood=slot;next=0;ntpStarted=false;quotaRoute.store(0);}
  if(!connected&&wasConnected){quotaRoute.store(0);startSlot(lastGood);}
  if(!connected&&millis()-attempt>=9000){
   startSlot(WiFiPanel::nextSaved(slot,saved));
  }
  wasConnected=connected;
  if(connected&&refreshRelay.exchange(false))next=0;
  if(WiFi.status()==WL_CONNECTED&&int32_t(millis()-next)>=0){
    if((!ntpStarted||millis()-lastNtp>=30000)&&time(nullptr)<1700000000){
     configTime(0,0,"time.cloudflare.com","time.google.com","pool.ntp.org");
     ntpStarted=true;lastNtp=millis();
    }
   bool ok=false;
   if(localRelayReachable()){
    WiFiClient client;
    ok=quotaFetch(client,"http://"+relay.toString()+":"+String(relayPort)+"/v1/quota",token,1);
   }
   next=millis()+30000;
  }
  vTaskDelay(pdMS_TO_TICKS(500));
 }
}
void setup(){
 Serial.begin(115200);
 settingsLine.reserve(768);
 configured=loadConfig();
 pinMode(BACKLIGHT,OUTPUT);digitalWrite(BACKLIGHT,LOW);
 pinMode(TOUCH_RESET,OUTPUT);digitalWrite(TOUCH_RESET,LOW);delay(10);digitalWrite(TOUCH_RESET,HIGH);delay(60);
 pinMode(TOUCH_IRQ,INPUT_PULLUP);Wire.begin(7,8,100000);Wire.setTimeOut(12);
 runningDisplay=scene.begin(50000000);
 if(runningDisplay){BootSplash::draw(scene);scene.flush();analogWrite(BACKLIGHT,155);bootSplashActive=true;bootSplashUntil=millis()+950u;}
 dataLock=xSemaphoreCreateMutex();
 if(configured&&dataLock)workerStarted=(xTaskCreatePinnedToCore(quotaWorker,"quota",16000,nullptr,1,nullptr,0)==pdPASS);
 if(!Dial::faceEnabled(current,providerMask,healthEnabled))current=nextEnabledFace(current,1);
 voiceStartup.arm(voiceEnabled);
 shownSince=millis();idlePower.start(shownSince);
}
// Write only validated preferences to device NVS; never return or log secrets.
bool savePortalChanges(const MayloSetupPortal::Changes& c,void*) {
 if(c.providerMask<1||c.providerMask>7)return false;
 String extraSsid[3],extraPw[3];
 for(unsigned i=0;i<3;i++){
  extraSsid[i]=wifiSsid[i+2];extraPw[i]=wifiPass[i+2];
  const auto & change=c.extra[i];
  if(c.clearExtra[i]){extraSsid[i]="";extraPw[i]="";}
  else if(change.ssid.length()){extraSsid[i]=change.ssid;extraPw[i]=change.markOpen?String(""):change.pass;}
 }
 for(auto seconds:c.dwellSec)if(seconds<3||seconds>60)return false;
 String net=ssid,pw=password,alt=ssid2,altPw=password2,ip=relay.toString(),key=String(token);
 uint16_t port=relayPort;
 bool networkChange=c.primary.ssid.length()||c.primary.pass.length()||c.primary.markOpen||
  c.backup.ssid.length()||c.backup.pass.length()||c.backup.markOpen||c.clearBackup||
  c.relayHost.length()||c.relayPort||c.relayToken.length();
 if(c.primary.ssid.length())net=c.primary.ssid;
 if(c.primary.markOpen)pw="";else if(c.primary.pass.length())pw=c.primary.pass;
 if(c.clearBackup){alt="";altPw="";}
 else {
  if(c.backup.ssid.length())alt=c.backup.ssid;
  if(c.backup.markOpen)altPw="";else if(c.backup.pass.length())altPw=c.backup.pass;
 }
 if(c.relayHost.length())ip=c.relayHost;
 if(c.relayPort)port=c.relayPort;
 if(c.relayToken.length())key=c.relayToken;
 IPAddress addr;
 if(networkChange&&(!net.length()||net.length()>32||pw.length()>64||alt.length()>32||altPw.length()>64||
  !addr.fromString(ip)||!privateIP(addr)||!port||!tokenOk(key.c_str())))return false;
 String all[5]={net,alt,extraSsid[0],extraSsid[1],extraSsid[2]};
 for(unsigned i=0;i<5;i++)for(unsigned j=0;j<i;j++)if(all[i].length()&&all[i]==all[j])return false;
 if(!prefs.begin("quota-dial",false))return false;
 auto put=[&](const char* k,const String& v){return v.length()?prefs.putString(k,v)>0:!prefs.isKey(k)||prefs.remove(k);};
 bool ok=true;
 if(networkChange){
  ok=put("ssid",net)&&put("pass",pw)&&put("ssid2",alt)&&put("pass2",altPw)&&
    put("relay",ip)&&prefs.putUShort("port",port)==sizeof(uint16_t)&&put("token",key);
 }
 for(unsigned i=0;ok&&i<3;i++)if(c.clearExtra[i]||c.extra[i].ssid.length()){
  String n(i+3);ok=put(("ssid"+n).c_str(),extraSsid[i])&&put(("pass"+n).c_str(),extraPw[i]);
 }
 if(ok)ok=prefs.putBool("health",c.healthEnabled)==sizeof(bool);
 if(ok)ok=prefs.putUChar("providers",c.providerMask)==sizeof(uint8_t);
 if(ok&&c.voiceEnabled&&voiceStartup.needsNewOptIn())ok=voiceStartup.clearGuardForNextBoot();
 if(ok)ok=prefs.putBool("voice",c.voiceEnabled)==sizeof(bool);
 for(unsigned i=0;ok&&i<4;i++){char key[9];snprintf(key,sizeof key,"dwell%u",i);ok=prefs.putUShort(key,c.dwellSec[i])==sizeof(uint16_t);}
 prefs.end();
 return ok;
}
void showSetupScreen(){
 scene.radialBackground(0x061218,0x153d45,1.f);
 auto ink=Dial::c565(0xecf8f4),soft=Dial::c565(0x89b8b8),accent=Dial::c565(0x46dfbe);
 Dial::centered(scene,"MAYLO SETUP",180,43,2,2,ink);
 // Wi-Fi signal mark with three arcs, distinct from the quota rings.
 Dial::arc(scene,180,89,16,Dial::pi*1.17f,Dial::pi*.66f,2,0x46dfbe,0x46dfbe);
 Dial::arc(scene,180,89,10,Dial::pi*1.17f,Dial::pi*.66f,2,0x46dfbe,0x46dfbe);
 scene.fillCircle(180,89,2,accent);
 if(!portal.active()){
  Dial::centered(scene,"STARTING WIFI",180,140,2,2,ink);
  Dial::centered(scene,"PLEASE WAIT",180,177,1,2,soft);
 }else{
  Dial::centered(scene,"WIFI NETWORK",180,107,1,2,soft);
  Dial::centered(scene,portal.ssid(),180,122,1,2,ink);
  Dial::centered(scene,"PASSWORD",180,149,1,2,soft);
  Dial::centered(scene,portal.passphrase(),180,165,2,2,accent);
  Dial::centered(scene,"OPEN IN BROWSER",180,204,1,2,soft);
  String address=portal.address().toString();
  Dial::centered(scene,address.c_str(),180,219,2,2,ink);
  unsigned seconds=portal.secondsLeft();char timer[28];
  snprintf(timer,sizeof timer,"%uM %02uS LEFT",seconds/60,seconds%60);
  Dial::centered(scene,timer,180,255,1,2,soft);
  Dial::centered(scene,"HOLD 3S TO EXIT",180,281,1,2,soft);
 }
 scene.flush();
}
void drawQuickSwitch(int y,bool on,bool retry=false){
 const auto label=Dial::c565(0xeaf5f4),soft=Dial::c565(0x91aeb2);
 scene.fillRoundRect(231,y+13,45,26,13,Dial::c565(on?0x1dcba8:0x31434b));
 scene.fillCircle(on?263:244,y+26,10,Dial::c565(on?0x062f2a:0x9aafb2));
 Dial::centered(scene,retry?"RETRY":on?"ON":"OFF",253,y+42,1,1,on?label:soft);
}
void showQuickSettings(){
 scene.radialBackground(0x060c12,0x182c32,1.f);
 const auto white=Dial::c565(0xeaf5f4),soft=Dial::c565(0x93adb3),accent=Dial::c565(0x36deb8);
 scene.fillRoundRect(155,37,50,5,2,Dial::c565(0x7f9b9d));
 Dial::centered(scene,"QUICK SETTINGS",180,56,2,2,white);
 scene.fillRoundRect(63,92,234,55,15,Dial::c565(0x1b3037));
 scene.drawRoundRect(63,92,234,55,15,Dial::c565(0x34565b));
 Dial::centered(scene,"MICROPHONE",145,104,2,1,white);
 Dial::centered(scene,"ON-DEVICE VOICE",145,126,1,1,soft);
 bool needsRetry=voiceStartup.needsNewOptIn();
 drawQuickSwitch(92,voiceEnabled&&!needsRetry,needsRetry);
 scene.fillRoundRect(55,155,250,55,15,Dial::c565(0x1b3037));
 scene.drawRoundRect(55,155,250,55,15,Dial::c565(0x34565b));
 Dial::centered(scene,"AUTO ROTATE",145,167,2,1,white);
 Dial::centered(scene,paused?"SCREEN LOCKED":"CYCLE SCREENS",145,189,1,1,soft);
 drawQuickSwitch(155,!paused);
 scene.fillRoundRect(69,218,222,55,15,Dial::c565(0x1b3037));
 scene.drawRoundRect(69,218,222,55,15,Dial::c565(0x34565b));
 Dial::centered(scene,"WI-FI",145,230,2,1,white);
 Dial::centered(scene,"SAVED NETWORKS",145,251,1,1,soft);
 scene.drawLine(244,235,258,245,accent);scene.drawLine(258,245,244,255,accent);
 scene.fillRoundRect(92,278,176,29,11,Dial::c565(0x10433d));
 scene.drawRoundRect(92,278,176,29,11,accent);
 const bool justRequested=refreshTappedAt&&millis()-refreshTappedAt<2500;
 Dial::centered(scene,justRequested?(WiFi.status()==WL_CONNECTED?"REFRESH REQUESTED":"WIFI OFFLINE"):
   "REFRESH STATS",180,288,1,1,accent);
 Dial::centered(scene,quickRestartAt?"RESTARTING":quickSaveFailed?"SAVE FAILED":"SWIPE UP / BACK",180,317,1,1,quickSaveFailed?Dial::c565(0xff9c78):soft);
 scene.flush();
}
void showWiFiPicker(){
 scene.radialBackground(0x060d17,0x163342,1.f);
 const auto white=Dial::c565(0xf2fbff),soft=Dial::c565(0x8cabb8),mint=Dial::c565(0x4fe5bd);
 Dial::centered(scene,"WI-FI NETWORKS",180,47,2,2,white);
 const auto saved=wifiSavedMask();
 const auto connecting=wifiSlot.load(),pending=requestedSlot.load();
 const bool connected=WiFi.status()==WL_CONNECTED;
 if(!saved)Dial::centered(scene,"NO SAVED NETWORKS",180,146,2,1,soft);
 for(unsigned i=0;i<WiFiPanel::count;i++){
  unsigned n=WiFiPanel::slotAt(saved,i);if(!n)break;
  const int y=WiFiPanel::top+i*WiFiPanel::step;
  const bool live=connected&&connecting==n&&pending==0;
  const bool busy=pending==n||(!connected&&connecting==n);
  scene.fillRoundRect(WiFiPanel::left,y,WiFiPanel::right-WiFiPanel::left,WiFiPanel::height,9,Dial::c565(live?0x114237:0x1a313c));
  scene.drawRoundRect(WiFiPanel::left,y,WiFiPanel::right-WiFiPanel::left,WiFiPanel::height,9,live?mint:Dial::c565(0x315464));
  scene.fillCircle(68,y+15,3,live?mint:busy?Dial::c565(0xffcc7c):soft);
  char name[23]{};
  const auto & raw=wifiSsid[n-1];
  size_t j=0;for(size_t k=0;k<raw.length()&&j<19;k++){
   const unsigned char c=raw[k];
   if(c>=32&&c<=126)name[j++]=char(c);
   else if((c&0xc0)!=0x80)name[j++]='?';
  }
  if(raw.length()>19&&j==19){name[16]='.';name[17]='.';name[18]='.';}
  scene.setTextColor(white);scene.setTextSize(1,1);scene.setCursor(81,y+12);scene.print(name);
  Dial::centered(scene,live?"CONNECTED":busy?"CONNECTING":"TAP TO JOIN",253,y+12,1,1,live?mint:soft);
 }
 scene.fillRoundRect(73,WiFiPanel::setupY,214,WiFiPanel::setupH,12,Dial::c565(0x145047));
 Dial::centered(scene,"ADD / EDIT NETWORK",180,WiFiPanel::setupY+14,1,2,white);
 Dial::centered(scene,"BACK",180,311,1,2,soft);
 scene.flush();
}
void closeQuickSettings(uint32_t now){
 pickerOpen=false;quickOpen=false;quickSaveFailed=false;shownSince=now;settledStart=true;lastFrame=0;
}
void openFullSetup(uint32_t now){
 closeQuickSettings(now);voiceUntil=0;
 if(voiceStartup.usable())MayloVoice::suspend();
 idlePower.interact(now);setupRequested.store(true);portalStarting=true;portalStartTime=now;lastSetupDraw=0;
}
void toggleQuickVoice(uint32_t now){
#if defined(MAYLO_ENABLE_VOICE) && MAYLO_ENABLE_VOICE
 bool enable=!voiceEnabled||voiceStartup.needsNewOptIn();
 // Reboot after saving, rather than attempting to stop/restart the vendor
 // speech task during a TLS handshake. This makes OFF unambiguously off.
 bool ok=true;
 if(enable&&(voiceStartup.state()==DeferredVoice::State::Off||voiceStartup.needsNewOptIn()))
  ok=voiceStartup.prepareExplicitEnableForNextBoot();
 if(ok&&prefs.begin("quota-dial",false)){ok=prefs.putBool("voice",enable)==sizeof(bool);prefs.end();}
 else ok=false;
 if(ok){voiceEnabled=enable;quickVoiceToggles++;if(voiceStartup.usable())MayloVoice::suspend();quickRestartAt=now+700;quickSaveFailed=false;}
 else quickSaveFailed=true;
#else
 quickSaveFailed=true;
#endif
 lastQuickDraw=0;
}
void wakeDisplay(uint32_t now){if(idlePower.interact(now)){analogWrite(BACKLIGHT,155);shownSince=now;settledStart=true;lastFrame=0;}}
void loop(){
 setupSerial();
 if(!runningDisplay){delay(80);return;}
 uint32_t now=millis();
 if(bootSplashActive){
  if(int32_t(now-bootSplashUntil)<0){delay(2);return;}
  bootSplashActive=false;shownSince=now;lastFrame=0;
 }
 static uint32_t touchCheck=0;
 if(now-touchCheck>=30){
  touchCheck=now;
  bool finger=false;int x=0,y=0;
  if(readTouch(finger,x,y)){
   if(finger){if(idlePower.sleeping){wakeDisplay(now);wakeConsumed=true;gesture=TouchGesture{};}else idlePower.interact(now);}
   else if(wakeConsumed){wakeConsumed=false;gesture=TouchGesture{};}
   auto event=wakeConsumed?TouchGesture::None:gesture.sample(finger,x,y,now);
   if(event==TouchGesture::OpenQuick&&!quickOpen&&!portalStarting&&!portal.active()){
    // A distinct vertical gesture can interrupt a horizontal transition safely.
    slideActive=false;slidePrepared=false;voiceUntil=0;serverPanel=false;quickOpen=true;quickOpens++;
    quickSaveFailed=false;lastQuickDraw=0;shownSince=now;settledStart=true;
    if(voiceStartup.usable())MayloVoice::suspend();
   }else if(quickOpen){
    if(!quickRestartAt){
     if(event==TouchGesture::OpenSetup)openFullSetup(now);
     else if(event==TouchGesture::CloseQuick){
      if(pickerOpen){pickerOpen=false;lastQuickDraw=0;}else closeQuickSettings(now);
     }
     else if(event==TouchGesture::Next&&gesture.maxMove<=24){
      if(pickerOpen){
       const int selection=WiFiPanel::hit(gesture.x0,gesture.y0,wifiSavedMask());
       if(selection==WiFiPanel::back){pickerOpen=false;lastQuickDraw=0;}
       else if(selection==WiFiPanel::setup)openFullSetup(now);
       else if(selection>0){requestedSlot.store(unsigned(selection));pickerSelections++;lastQuickDraw=0;}
      }else switch(QuickPanel::hit(gesture.x0,gesture.y0)){
       case QuickPanel::Action::Voice:toggleQuickVoice(now);break;
       case QuickPanel::Action::Rotate:paused=!paused;if(paused)locks++;else unlocks++;lastQuickDraw=0;break;
       case QuickPanel::Action::WiFi:pickerOpen=true;pickerOpens++;lastQuickDraw=0;break;
       case QuickPanel::Action::Refresh:
        if(!refreshTappedAt||now-refreshTappedAt>=2500){
         if(WiFi.status()==WL_CONNECTED)refreshRelay.store(true);
         refreshTappedAt=now;
        }
        lastQuickDraw=0;break;
       case QuickPanel::Action::Back:closeQuickSettings(now);break;
       default:break;
      }
     }
    }
   }else{
   if(event==TouchGesture::Started&&!slideActive&&!portalStarting&&!portal.active()){
    // Do not rotate away while a finger is deciding whether to lock or swipe.
    voiceUntil=0;shownSince=now;settledStart=true;
   }
   if(event==TouchGesture::ToggleHold&&!slideActive){
    if(portal.active()){portal.cancel();setupRequested.store(false);portalStarting=false;shownSince=now;settledStart=true;lastFrame=0;}
    else if(!portalStarting){
     holdBeforeSetup=paused;paused=!paused;if(paused)locks++;else unlocks++;
     shownSince=now;settledStart=true;lastFrame=0;
    }
   }
   if(event==TouchGesture::OpenSetup&&!slideActive&&!portal.active()&&!portalStarting){
    if(gesture.holdSent)paused=holdBeforeSetup;
    openFullSetup(now);
   }
   bool consumed=false;
   if(!slideActive&&!portalStarting&&!portal.active()&&current==4){
    if(event==TouchGesture::CloseQuick&&serverPanel){
     serverPanel=false;shownSince=now;settledStart=true;lastFrame=0;consumed=true;
    }else if(event==TouchGesture::Next&&gesture.maxMove<=24){
     consumed=true;
     if(!serverPanel){serverPanel=true;serverPanelSince=now;refreshTappedAt=0;voiceUntil=0;}
     else if(now-serverPanelSince>=serverSlideMs&&gesture.x0>=104&&gesture.x0<=256&&gesture.y0>=287&&gesture.y0<=312){
      if(WiFi.status()==WL_CONNECTED&&(!refreshTappedAt||now-refreshTappedAt>=2500)){
       refreshRelay.store(true);refreshTappedAt=now;
      }
     }else if(gesture.y0<=104){serverPanel=false;shownSince=now;settledStart=true;}
     lastFrame=0;
    }
   }
   if(!consumed&&(event==TouchGesture::Next||event==TouchGesture::Previous)&&!slideActive&&!portalStarting&&!portal.active()&&Dial::faceCount(providerMask,healthEnabled)>=2){
    serverPanel=false;
    slideDirection=event==TouchGesture::Next?1:-1;
    slideTarget=nextEnabledFace(current,slideDirection);
    swipes++;
    if(scene.slideReady()){slideActive=true;slidePrepared=false;slideStarted=now;}
    else{current=slideTarget;shownSince=now;settledStart=false;}
    lastFrame=0;
   }
   }
  }
 }
 voiceStartup.tick(renderedFirstFace&&!paused&&!gesture.down&&!quickOpen&&!portalStarting&&!portal.active());
 if(quickOpen){
  if(quickRestartAt&&int32_t(now-quickRestartAt)>=0){Serial.flush();ESP.restart();}
  if(idlePower.poll(now,gesture.down||quickRestartAt!=0))analogWrite(BACKLIGHT,0);
  if(idlePower.sleeping){delay(20);return;}
  if(lastQuickDraw==0||now-lastQuickDraw>=220){lastQuickDraw=now;if(pickerOpen)showWiFiPicker();else showQuickSettings();}
  delay(5);return;
 }
 if(portalStarting||portal.active()){
  if(portalStarting&&(!workerStarted||workerQuiescent.load())){
   portal.setExtras(wifiSavedMask(),healthEnabled);portal.setProviderMask(providerMask);portal.setDwellSeconds(dwellSec);portal.setVoiceEnabled(voiceEnabled&&!voiceStartup.needsNewOptIn());
   if(portal.begin(savePortalChanges,nullptr)){portalOpens++;portalStarting=false;}
   else{portalStarting=false;setupRequested.store(false);shownSince=now;}
  }
  if(portalStarting&&now-portalStartTime>10000){portalStarting=false;setupRequested.store(false);}
  if(portal.active())portal.handle();
  auto event=portal.takeEvent();
  if(event==MayloSetupPortal::Event::Saved){delay(100);ESP.restart();}
  else if(event==MayloSetupPortal::Event::Cancelled||event==MayloSetupPortal::Event::Expired){
   setupRequested.store(false);portalStarting=false;shownSince=now;settledStart=true;lastFrame=0;
  }
  if(portalStarting||portal.active()){
   if(now-lastSetupDraw>=250u){lastSetupDraw=now;showSetupScreen();}
   delay(5);return;
  }
 }
 voicePriority.applyIfReady(voiceStartup.usable());
 if(voiceStartup.usable()){
  if(paused||gesture.down||portalStarting||portal.active()||serverPanel)MayloVoice::suspend();
  else MayloVoice::resume();
  int face=MayloVoice::take();
  if(face>=0&&(face<3||face==4)&&Dial::faceEnabled(unsigned(face),providerMask,healthEnabled)&&!paused&&!gesture.down&&!slideActive){
   wakeDisplay(now);voiceHits++;voiceLastFace=face;voiceUntil=now+20000u;shownSince=now;settledStart=true;lastFrame=0;
   if(current!=unsigned(face)){
    slideTarget=unsigned(face);slideDirection=1;
    if(scene.slideReady()){slideActive=true;slidePrepared=false;slideStarted=now;}
    else current=unsigned(face);
   }
  }
 }
 bool voiceFocus=voiceUntil&&int32_t(voiceUntil-now)>0;
 if(voiceUntil&&!voiceFocus){voiceUntil=0;shownSince=now;settledStart=true;lastFrame=0;}
 if(idlePower.poll(now,gesture.down||portalStarting||portal.active()||slideActive||voiceFocus))analogWrite(BACKLIGHT,0);
 if(idlePower.sleeping){delay(20);return;}
 bool single=Dial::faceCount(providerMask,healthEnabled)<=1;
 unsigned screenDwell=faceDwell(current);
 if(!paused&&!single&&!voiceFocus&&!gesture.down&&!slideActive&&!serverPanel&&now-shownSince>=screenDwell){
  current=nextEnabledFace(current,1);shownSince=now;settledStart=false;screenDwell=faceDwell(current);
 }
 unsigned elapsed=now-shownSince;
 if(gesture.down&&!paused&&!slideActive&&elapsed>screenDwell-Dial::fade)elapsed=screenDwell-Dial::fade;
 bool animating=slideActive||(serverPanel&&now-serverPanelSince<serverSlideMs)||(!paused&&!single&&!voiceFocus&&!serverPanel&&((!settledStart&&elapsed< Dial::progressDuration+80) || elapsed>=screenDwell-Dial::fade));
 if(now-lastFrame>=(animating?33u:500u)){
  lastFrame=now;
  Dial::Reading readings[3];
  Snapshot snap;
  unsigned age=0;
  if(!configured){for(int i=0;i<3;i++)readings[i]=Dial::demo(i);}
  else{
   if(dataLock&&xSemaphoreTake(dataLock,0)==pdTRUE){snap=latest;xSemaphoreGive(dataLock);}
   age=snap.fetched?(millis()-snap.received)/1000:0;
   if(snap.fetched&&age<900)for(int i=0;i<3;i++)readings[i]=snap.readings[i];
   for(int i=0;i<3;i++){
    auto& reading=readings[i];
    if(reading.first.reset>age)reading.first.reset-=age;else reading.first.reset=0;
    if(reading.second.reset>age)reading.second.reset-=age;else reading.second.reset=0;
   }
  }
  char voiceStatus[30];snprintf(voiceStatus,sizeof voiceStatus,"VOICE HOLD / %uS",voiceFocus?unsigned((voiceUntil-now+999)/1000):0);
  auto statusFor=[&](unsigned face)->const char*{
   if(gesture.down&&gesture.holdSent&&!gesture.handled)return "KEEP HOLDING FOR SETUP";
   if(paused)return "LOCKED / HOLD 3S";
   if(voiceFocus)return voiceStatus;
   if(!configured)return "DEMO / QUOTA LEFT";
   if(WiFi.status()!=WL_CONNECTED)return "WIFI OFFLINE";
   if(!snap.fetched||age>=900)return "RELAY OFFLINE";
   if(age>300)return "LAST READING";
   if(snap.demo)return "DEMO / QUOTA LEFT";
   if(face<3&&readings[face].first.pct<0&&readings[face].second.pct<0)return "NO PROVIDER DATA";
   return "LIVE / QUOTA LEFT";
  };
  auto render=[&](unsigned face,unsigned time,bool held,bool settled,bool locked){
   if(face==4){
    scene.radialBackground(0x100c25,0x332364,1.f);
    auto white=Dial::c565(0xf0f9ff),muted=Dial::c565(0xb8afd8);
    const auto & h=snap.server;
    uint64_t nowEpoch=uint64_t(::time(nullptr));
    bool dated=h.updated>=1700000000;
    bool recent=snap.fetched&&age<900&&dated&&nowEpoch>=1700000000&&h.updated<=nowEpoch+30&&nowEpoch<=h.updated+600;
    uint8_t state=recent?h.status:0;
    auto statusInk=Dial::c565(state==1?0x47dfb9:state==2?0xffcc72:state==3?0xff877c:0xb8afd8);
    const float reveal=serverPanel?Dial::ease(float(now-serverPanelSince)/serverSlideMs):0.f;
    auto between=[&](int a,int b){return a+int((b-a)*reveal);};
    Dial::centered(scene,snap.demo?"SERVER DEMO":"SERVER HEALTH",180,between(48,34),2,2,white);
    Dial::centered(scene,state==1?"HEALTHY":state==2?"DEGRADED":state==3?"OFFLINE":dated&&!recent?"STALE":"NO DATA",180,between(91,68),3,2,statusInk);
    const char* labels[]={"CPU","RAM","DISK"};
    const int values[]={h.cpu,h.ram,h.disk};
    char buf[32];
    for(unsigned i=0;i<3;i++){
     const int y=between(139+i*40,104+i*24);
     Dial::centered(scene,labels[i],93,y,2,1,muted);
     const int v=recent?values[i]:-1;
     scene.fillRoundRect(122,y+2,104,10,5,Dial::c565(0x41336b));
     if(v>0)scene.fillRoundRect(122,y+2,1+103*v/100,10,4,statusInk);
     if(v>=0)snprintf(buf,sizeof buf,"%d%%",v);else snprintf(buf,sizeof buf,"--");
     Dial::centered(scene,buf,257,y,2,1,white);
    }
    Dial::centered(scene,recent&&h.site>=0?(h.site?"SITE UP":"SITE DOWN"):"SITE --",180,between(268,176),2,1,white);
    if(recent&&h.hasUptime)snprintf(buf,sizeof buf,"UP %luD %luH",(unsigned long)(h.uptime/86400),(unsigned long)(h.uptime/3600%24));
    else snprintf(buf,sizeof buf,"%s",statusFor(face));
    if(serverPanel){
     Dial::centered(scene,buf,180,between(301,193),1,1,muted);
     Dial::centered(scene,"READ-ONLY MONITOR",180,229,1,1,muted);
     scene.fillRoundRect(104,287,152,25,10,Dial::c565(0x555af2));
     Dial::centered(scene,WiFi.status()!=WL_CONNECTED?"WIFI OFFLINE":
        refreshTappedAt&&now-refreshTappedAt<2500?"REFRESH REQUESTED":"REFRESH",180,295,1,1,white);
     if(reveal>=0.99f)Dial::centered(scene,"SWIPE UP TO CLOSE",180,321,1,1,muted);
    }else{
     Dial::indicators(scene,4,providerMask,287,statusInk,Dial::c565(0x41336b),healthEnabled);
     Dial::centered(scene,buf,180,301,1,1,muted);
     Dial::centered(scene,"TAP FOR DETAILS",180,317,1,1,muted);
    }
   }
   else if(face==3)Dial::overview(scene,readings,time,statusFor(face),held,settled,locked,providerMask,faceDwell(face),healthEnabled);
   else Dial::draw(scene,face,readings[face],time,statusFor(face),held,settled,locked,providerMask,faceDwell(face),healthEnabled);
  };
  unsigned a=micros();
  if(slideActive){
   if(!slidePrepared){
    render(current,Dial::progressDuration,true,true,paused);scene.captureSlide(0);
    render(slideTarget,Dial::progressDuration,true,true,paused);scene.captureSlide(1);
    slidePrepared=true;slideStarted=millis();now=slideStarted;
   }
   float f=Dial::ease(float(now-slideStarted)/slideDuration);
   scene.slideFrame(unsigned(f*360+.5f),slideDirection);
   if(now-slideStarted>=slideDuration){current=slideTarget;slideActive=false;shownSince=now;settledStart=true;}
  }else render(current,elapsed,paused||single||voiceFocus,settledStart,paused);
  unsigned b=micros();scene.flush();renderedFirstFace=true;
  if(animating){
   drawUs=b-a;flushUs=scene.lastTransferUs();
   if(prevAnimUs&&a-prevAnimUs<150000)framePeriodUs=a-prevAnimUs;
   prevAnimUs=a;
  }else prevAnimUs=0;
 }
 delay(1);
}
