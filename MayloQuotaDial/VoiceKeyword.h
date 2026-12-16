#pragma once
#include <Arduino.h>

#if defined(MAYLO_ENABLE_VOICE) && MAYLO_ENABLE_VOICE
#include <ESP_I2S.h>
#include <ESP_SR.h>
#include <esp_partition.h>
#include <atomic>

namespace MayloVoice {
inline I2SClass microphone;
inline std::atomic<int> pending{-1};
inline std::atomic<bool> listening{false};
inline bool started=false;
inline const sr_cmd_t phrases[]={
  {0,"Gemini"},{0,"Gem in eye"},{0,"Jem in eye"},{0,"Jem in ay"},{0,"Jem ee nye"},
  {1,"Claude"},{1,"Clawed"},
  {2,"Open A I"},{2,"Open eye"},
  {4,"Server health"}
};
inline void event(sr_event_t event,int face,int){
  if(!listening.load()) return;
  if(event==SR_EVENT_COMMAND&&face>=0&&(face<3||face==4))pending.store(face);
  if(event==SR_EVENT_COMMAND||event==SR_EVENT_TIMEOUT)ESP_SR.setMode(SR_MODE_COMMAND);
}
inline bool begin(){
  if(started)return true;
  const auto* model=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_ANY,"model");
  // Official Arduino 3.3.12 model is 3,340,296 bytes. Decline erased/missing slots.
  uint32_t head=0xffffffff;
  if(!model||model->size<3340296u||esp_partition_read(model,0,&head,sizeof(head))!=ESP_OK||head==0xffffffff||head==0)
    return false;
  microphone.setPinsPdmRx(45,46);
  microphone.setTimeout(120);
  if(!microphone.begin(I2S_MODE_PDM_RX,16000,I2S_DATA_BIT_WIDTH_16BIT,I2S_SLOT_MODE_MONO))return false;
  ESP_SR.onEvent(event);
  started=ESP_SR.begin(microphone,phrases,sizeof(phrases)/sizeof(phrases[0]),SR_CHANNELS_MONO,SR_MODE_COMMAND,"M");
  if(!started){microphone.end();return false;}
  // The pinned vendor wrapper actually disables AFE WakeNet only when
  // transitioning WAKEWORD -> COMMAND. Start listening to names only after
  // applying both official mode calls; actual audio stays in device RAM.
  ESP_SR.setMode(SR_MODE_WAKEWORD);
  ESP_SR.setMode(SR_MODE_COMMAND);
  listening.store(true);
  return true;
}
inline bool ready(){return started;}
inline void suspend(){
  if(!started||!listening.exchange(false))return;
  pending.store(-1);
  ESP_SR.pause();
}
inline void resume(){
  if(!started||listening.exchange(true))return;
  pending.store(-1);
  ESP_SR.setMode(SR_MODE_COMMAND);
  ESP_SR.resume();
}
inline int take(){return listening.load()?pending.exchange(-1):-1;}
inline void stop(){
  if(!started)return;
  // Resume SR tasks before end so the library can receive their shutdown acknowledgment.
  listening.store(false);pending.store(-1);
  ESP_SR.setMode(SR_MODE_OFF);
  ESP_SR.resume();
  ESP_SR.end();
  microphone.end();
  started=false;
}
}
#else
namespace MayloVoice {
inline bool begin(){return false;}
inline bool ready(){return false;}
inline void suspend(){}
inline void resume(){}
inline int take(){return -1;}
inline void stop(){}
}
#endif
