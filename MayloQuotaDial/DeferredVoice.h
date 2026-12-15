#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <atomic>
#include "VoiceKeyword.h"

class DeferredVoice {
 public:
  enum class State : uint8_t { Off, Waiting, Starting, Probation, Ready, Guarded, LowMemory, Failed, TimedOut };
  void arm(bool on) { state_ = on ? State::Waiting : State::Off; }
  State state() const { return state_.load(); }
  bool usable() const { auto s=state(); return s==State::Ready||s==State::Probation; }
  void tick(bool renderedAndSafe) {
    const uint32_t now=millis();
    allowed_.store(renderedAndSafe);
    if(!renderedAndSafe&&usable())MayloVoice::suspend();
    switch(state()) {
      case State::Waiting:
        if(!renderedAndSafe){firstFrameAt_=0;return;}
        if(!firstFrameAt_){firstFrameAt_=now;return;}
        if(now-firstFrameAt_<5000)return;
        start(now);return;
      case State::Starting:
        if(now-startedAt_>=18000) {
          State expected=State::Starting;
          state_.compare_exchange_strong(expected,State::TimedOut);
          // Do not force-delete a vendor init task with unknown driver/heap ownership.
          // Keep the NVS guard set. Subsequent boots stay voice-disabled.
        }
        return;
      case State::Probation:
        if(now-probationAt_.load()>=20000 && setGuard(false))state_=State::Ready;
        return;
      default:return;
    }
  }
  static const char* label(State s) {
    switch(s){
      case State::Waiting:return "waiting for display";
      case State::Starting:return "starting";
      case State::Probation:return "ready probation";
      case State::Ready:return "ready";
      case State::Guarded:return "boot guard";
      case State::LowMemory:return "low memory";
      case State::Failed:return "init failed";
      case State::TimedOut:return "init timed out";
      default:return "off";
    }
  }
  const char* label() const {return label(state());}
  // Optional deliberate service action; refuses while initializer might still run.
  bool needsNewOptIn() const {
    auto s=state(); return s==State::Guarded || s==State::Failed || s==State::TimedOut || s==State::LowMemory;
  }
  bool clearGuardForNextBoot() {
    return needsNewOptIn() && setGuard(false);
  }
  // A physical quick-settings tap is an explicit opt-in, including when a
  // previously disabled user preference concealed a guard from an earlier boot.
  bool prepareExplicitEnableForNextBoot() {
    auto s=state(); return (s==State::Off || needsNewOptIn()) && setGuard(false);
  }
 private:
  static constexpr char guardNs[]="maylo-voice";
  std::atomic<State> state_{State::Off};
  std::atomic<bool> allowed_{false};
  std::atomic<uint32_t> probationAt_{0};
  uint32_t firstFrameAt_=0, startedAt_=0;
  bool setGuard(bool on) {
    Preferences p;
    if(!p.begin(guardNs,false))return false;
    bool ok=p.putBool("initializing",on)==sizeof(uint8_t);
    p.end(); return ok;
  }
  bool alreadyGuarded(){
    Preferences p;
    if(!p.begin(guardNs,true))return false;
    bool marked=p.getBool("initializing",false);
    p.end();return marked;
  }
  void start(uint32_t now) {
    if(alreadyGuarded()){state_=State::Guarded;return;}
    const uint32_t caps=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
    // Conservative preflight, not proof vendor allocations will all succeed.
    if(heap_caps_get_free_size(caps)<72*1024u ||
       heap_caps_get_largest_free_block(caps)<32*1024u ||
       heap_caps_get_free_size(MALLOC_CAP_SPIRAM)<4*1024*1024u) {
      state_=State::LowMemory;return;
    }
    if(!setGuard(true)){state_=State::Failed;return;}
    startedAt_=now;state_=State::Starting;
    if(xTaskCreatePinnedToCore(worker,"maylo-voice-init",8192,this,1,nullptr,0)!=pdPASS)state_=State::Failed;
  }
  static void worker(void* arg) {
    auto& self=*static_cast<DeferredVoice*>(arg);
    bool ok=MayloVoice::begin();
    if(ok&&!self.allowed_.load())MayloVoice::suspend();
    self.probationAt_=millis();
    State expected=State::Starting;
    if(!self.state_.compare_exchange_strong(expected,ok?State::Probation:State::Failed) && ok)MayloVoice::suspend();
    vTaskDelete(nullptr);
  }
};
