#include <Arduino_GFX_Library.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <Wire.h>
#include <esp_heap_caps.h>
#include "Dial.h"
#include "TouchGesture.h"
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
// Normal builds never arm the microphone; even voice builds require a portal opt-in.
bool voiceEnabled=false;
uint32_t voiceUntil=0,voiceHits=0;
int voiceLastFace=-1;
DeferredVoice voiceStartup;
VoicePriority voicePriority;
bool renderedFirstFace=false;
bool bootSplashActive=false;
uint32_t bootSplashUntil=0;
IdlePower idlePower;
bool wakeConsumed=false;

uint16_t dwellSec[4]={5,5,5,8};
unsigned faceDwell(unsigned face){return unsigned(dwellSec[face<4?face:0])*1000u;}
uint32_t portalStartTime=0, lastSetupDraw=0;
uint32_t portalOpens=0;
struct Snapshot { Dial::Reading readings[3]; uint32_t received=0; bool fetched=false; } latest;
String ssid, password, ssid2, password2, settingsLine;
IPAddress relay;
uint16_t relayPort=8776;
char token[97]="";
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
#if defined(MAYLO_ENABLE_VOICE) && MAYLO_ENABLE_VOICE
 voiceEnabled=prefs.getBool("voice",false);
#endif
 for(unsigned i=0;i<4;i++){char key[9];snprintf(key,sizeof key,"dwell%u",i);uint16_t n=prefs.getUShort(key,i==3?8:5);dwellSec[i]=(n>=3&&n<=60)?n:(i==3?8:5);}
 ssid=prefs.getString("ssid","");
 password=prefs.getString("pass","");
 ssid2=prefs.getString("ssid2",""); password2=prefs.getString("pass2","");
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
   Serial.printf("Animation perf: draw %lu us / flush %lu us / period %lu us\n", (unsigned long)drawUs,(unsigned long)flushUs,(unsigned long)framePeriodUs);
   Serial.printf("Pipeline: %s\n",scene.asyncTransfer()?"async double buffer":"synchronous");
   Serial.printf("Touch events: swipe %lu / lock %lu / unlock %lu / %s\n",(unsigned long)swipes,(unsigned long)locks,(unsigned long)unlocks,paused?"locked":"unlocked");
   Serial.printf("Setup: %s / selected providers %u / opens %lu\n",portal.active()?"active":portalStarting?"starting":"inactive",(unsigned)Dial::providerCount(providerMask),(unsigned long)portalOpens);
   Serial.printf("Display power: %s / idle %lu s\n",idlePower.sleeping?"sleeping":"awake",(unsigned long)((millis()-idlePower.lastInteraction)/1000u));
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
void quotaWorker(void*){
 WiFi.mode(WIFI_STA);WiFi.setAutoReconnect(false);WiFi.persistent(false);
 bool alternate=false,wasConnected=false;
 WiFi.begin(ssid.c_str(),password.c_str());
 unsigned next=0,attempt=millis();
 for(;;){
  if(setupRequested.load()){
   workerQuiescent.store(true);
   while(setupRequested.load())vTaskDelay(pdMS_TO_TICKS(50));
   workerQuiescent.store(false);
   WiFi.mode(WIFI_STA);WiFi.setAutoReconnect(false);WiFi.persistent(false);
   alternate=false;wasConnected=false;next=0;attempt=millis();WiFi.begin(ssid.c_str(),password.c_str());
  }
  bool connected=WiFi.status()==WL_CONNECTED;
  if(connected&&!wasConnected){next=0;}
  if(!connected&&wasConnected){attempt=millis();}
  if(!connected&&millis()-attempt>=15000){
   WiFi.disconnect(false,false);
   alternate=ssid2.length()? !alternate:false;
   WiFi.begin(alternate?ssid2.c_str():ssid.c_str(),alternate?password2.c_str():password.c_str());
   attempt=millis();
  }
  wasConnected=connected;
  if(WiFi.status()==WL_CONNECTED&&int32_t(millis()-next)>=0){
   HTTPClient http;WiFiClient client;
   String url="http://"+relay.toString()+":"+String(relayPort)+"/v1/quota";
   if(http.begin(client,url)){
    http.setConnectTimeout(2500);http.setTimeout(2500);
    http.addHeader("Authorization",String("Bearer ")+token);
    if(http.GET()==200&&http.getSize()>=0&&http.getSize()<=1800){
     JsonDocument doc;
     if(!deserializeJson(doc,http.getString())&&doc["version"]==1){
      Snapshot s; const char* names[]={"gemini","claude","openai"};
      for(int i=0;i<3;i++){
       auto item=doc[names[i]].as<JsonObjectConst>();
       metric(item["first"],s.readings[i].first);metric(item["second"],s.readings[i].second);
      }
      s.received=millis();s.fetched=true;
      if(xSemaphoreTake(dataLock,pdMS_TO_TICKS(100))==pdTRUE){latest=s;xSemaphoreGive(dataLock);}
      next=millis()+30000;
     }
    }
    http.end();
   }
   if(int32_t(millis()-next)>=0)next=millis()+30000;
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
 if(configured&&dataLock)workerStarted=(xTaskCreatePinnedToCore(quotaWorker,"quota",10000,nullptr,1,nullptr,0)==pdPASS);
 if(!Dial::faceEnabled(current,providerMask))current=Dial::nextFace(current,1,providerMask);
 voiceStartup.arm(voiceEnabled);
 shownSince=millis();idlePower.start(shownSince);
}
// Write only validated preferences to device NVS; never return or log secrets.
bool savePortalChanges(const MayloSetupPortal::Changes& c,void*) {
 if(c.providerMask<1||c.providerMask>7)return false;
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
 if(!prefs.begin("quota-dial",false))return false;
 auto put=[&](const char* k,const String& v){return v.length()?prefs.putString(k,v)>0:!prefs.isKey(k)||prefs.remove(k);};
 bool ok=true;
 if(networkChange){
  ok=put("ssid",net)&&put("pass",pw)&&put("ssid2",alt)&&put("pass2",altPw)&&
    put("relay",ip)&&prefs.putUShort("port",port)==sizeof(uint16_t)&&put("token",key);
 }
 if(ok)ok=prefs.putUChar("providers",c.providerMask)==sizeof(uint8_t);
#if defined(MAYLO_ENABLE_VOICE) && MAYLO_ENABLE_VOICE
 if(ok&&c.voiceEnabled&&voiceStartup.needsNewOptIn())ok=voiceStartup.clearGuardForNextBoot();
 if(ok)ok=prefs.putBool("voice",c.voiceEnabled)==sizeof(bool);
#endif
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
    voiceUntil=0;if(voiceStartup.usable())MayloVoice::suspend();idlePower.interact(now);setupRequested.store(true);portalStarting=true;portalStartTime=now;lastSetupDraw=0;
   }
   if((event==TouchGesture::Next||event==TouchGesture::Previous)&&!slideActive&&!portalStarting&&!portal.active()&&Dial::providerCount(providerMask)>=2){
    slideDirection=event==TouchGesture::Next?1:-1;
    slideTarget=Dial::nextFace(current,slideDirection,providerMask);
    swipes++;
    if(scene.slideReady()){slideActive=true;slidePrepared=false;slideStarted=now;}
    else{current=slideTarget;shownSince=now;settledStart=false;}
    lastFrame=0;
   }
  }
 }
 voiceStartup.tick(renderedFirstFace&&!paused&&!gesture.down&&!portalStarting&&!portal.active());
 if(portalStarting||portal.active()){
  if(portalStarting&&(!workerStarted||workerQuiescent.load())){
   portal.setProviderMask(providerMask);portal.setDwellSeconds(dwellSec);portal.setVoiceEnabled(voiceEnabled&&!voiceStartup.needsNewOptIn());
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
  if(paused||gesture.down||portalStarting||portal.active())MayloVoice::suspend();
  else MayloVoice::resume();
  int face=MayloVoice::take();
  if(face>=0&&face<3&&Dial::faceEnabled(unsigned(face),providerMask)&&!paused&&!gesture.down&&!slideActive){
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
 bool single=Dial::providerCount(providerMask)==1;
 unsigned screenDwell=faceDwell(current);
 if(!paused&&!single&&!voiceFocus&&!gesture.down&&!slideActive&&now-shownSince>=screenDwell){
  current=Dial::nextFace(current,1,providerMask);shownSince=now;settledStart=false;screenDwell=faceDwell(current);
 }
 unsigned elapsed=now-shownSince;
 if(gesture.down&&!paused&&!slideActive&&elapsed>screenDwell-Dial::fade)elapsed=screenDwell-Dial::fade;
 bool animating=slideActive||(!paused&&!single&&!voiceFocus&&((!settledStart&&elapsed< Dial::progressDuration+80) || elapsed>=screenDwell-Dial::fade));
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
   if(face<3&&readings[face].first.pct<0&&readings[face].second.pct<0)return "NO PROVIDER DATA";
   return "LIVE / QUOTA LEFT";
  };
  auto render=[&](unsigned face,unsigned time,bool held,bool settled,bool locked){
   if(face==3)Dial::overview(scene,readings,time,statusFor(face),held,settled,locked,providerMask,faceDwell(face));
   else Dial::draw(scene,face,readings[face],time,statusFor(face),held,settled,locked,providerMask,faceDwell(face));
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
