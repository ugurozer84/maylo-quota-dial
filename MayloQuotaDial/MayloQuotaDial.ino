#include <Arduino_GFX_Library.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <Wire.h>
#include <esp_heap_caps.h>
#include "Dial.h"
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
  return true;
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
   _framebuffer=finished;spareFrame=nullptr;xSemaphoreGive(frameFree);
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
struct Snapshot { Dial::Reading readings[3]; uint32_t received=0; bool fetched=false; } latest;
String ssid, password, ssid2, password2, settingsLine;
IPAddress relay;
uint16_t relayPort=8776;
char token[97]="";
bool configured=false, runningDisplay=false, overlong=false, paused=false, restartQueued=false;
unsigned lastTap=0, shownSince=0, lastFrame=0, current=0;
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
bool readTouch(){
 Wire.beginTransmission(0x15); Wire.write(0x02);
 if(Wire.endTransmission(false)!=0 || Wire.requestFrom(uint8_t(0x15),uint8_t(1))!=1)return false;
 return (Wire.read()&0x0F)!=0;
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
      bool any=false;
      for(int i=0;i<3;i++){
       auto item=doc[names[i]].as<JsonObjectConst>();
       metric(item["first"],s.readings[i].first);metric(item["second"],s.readings[i].second);
       if(s.readings[i].first.pct>=0||s.readings[i].second.pct>=0)any=true;
      }
      s.received=millis();s.fetched=true;
      if(xSemaphoreTake(dataLock,pdMS_TO_TICKS(100))==pdTRUE){latest=s;xSemaphoreGive(dataLock);}
      next=millis()+(any?210000:60000);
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
 if(runningDisplay){scene.fillScreen(0);scene.flush();analogWrite(BACKLIGHT,155);}
 dataLock=xSemaphoreCreateMutex();
 if(configured&&dataLock)xTaskCreatePinnedToCore(quotaWorker,"quota",10000,nullptr,1,nullptr,0);
 shownSince=millis();
}
void loop(){
 setupSerial();
 if(!runningDisplay){delay(80);return;}
 uint32_t now=millis();
 static uint32_t touchCheck=0, tapsDeadline=0;
 static bool down=false;
 if(now-touchCheck>=40){
  touchCheck=now;
  bool touched=readTouch();
  if(touched&&!down&&now-lastTap>=110){
   lastTap=now;
   if(tapsDeadline){paused=!paused;shownSince=now;tapsDeadline=0;}
   else tapsDeadline=now+310;
  }
  down=touched;
 }
 if(tapsDeadline&&int32_t(now-tapsDeadline)>=0){tapsDeadline=0;current=(current+1)%4;shownSince=now;}
 unsigned screenDwell=current==3?Dial::overviewDwell:Dial::dwell;
 if(!paused&&now-shownSince>=screenDwell){current=(current+1)%4;shownSince=now;screenDwell=current==3?Dial::overviewDwell:Dial::dwell;}
 unsigned elapsed=now-shownSince;
 bool animating=!paused&&(elapsed< int(Dial::progressDuration)+80 || elapsed>=screenDwell-Dial::fade);
 // Do not continually transmit identical full frames in the dwell phase.
 if(now-lastFrame>=(animating?33u:500u)){
  lastFrame=now;
  Dial::Reading readings[3];
  const char* status=paused?"DEMO / HOLD":"DEMO / QUOTA LEFT";
  if(!configured){for(int i=0;i<3;i++)readings[i]=Dial::demo(i);}
  else{
   Snapshot snap;
   if(dataLock&&xSemaphoreTake(dataLock,0)==pdTRUE){snap=latest;xSemaphoreGive(dataLock);}
   unsigned age=snap.fetched?(millis()-snap.received)/1000:0;
   if(snap.fetched&&age<900)for(int i=0;i<3;i++)readings[i]=snap.readings[i];
   for(int i=0;i<3;i++){
    auto& reading=readings[i];
    if(reading.first.reset>age)reading.first.reset-=age;else reading.first.reset=0;
    if(reading.second.reset>age)reading.second.reset-=age;else reading.second.reset=0;
   }
   if(WiFi.status()!=WL_CONNECTED)status="WIFI OFFLINE";
   else if(!snap.fetched||age>=900)status="RELAY OFFLINE";
   else if(age>300)status="LAST READING";
   else if(current<3&&readings[current].first.pct<0&&readings[current].second.pct<0)status="NO PROVIDER DATA";
   else status=paused?"HOLD / QUOTA LEFT":"LIVE / QUOTA LEFT";
  }
  unsigned a=micros();
  if(current==3)Dial::overview(scene,readings,elapsed,status,paused);
  else Dial::draw(scene,current,readings[current],elapsed,status,paused);
  unsigned b=micros();scene.flush();unsigned c=micros();
  if(animating){
   drawUs=b-a;flushUs=scene.lastTransferUs();
   if(prevAnimUs&&a-prevAnimUs<150000)framePeriodUs=a-prevAnimUs;
   prevAnimUs=a;
  }else prevAnimUs=0;
 }
 delay(2);
}
