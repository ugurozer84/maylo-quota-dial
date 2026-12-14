#pragma once
#include <cstdint>
struct IdlePower {
 static constexpr uint32_t sleepAfterMs=600000u;
 uint32_t lastInteraction=0;
 bool sleeping=false;
 void start(uint32_t now){lastInteraction=now;sleeping=false;}
 bool interact(uint32_t now){bool woke=sleeping;lastInteraction=now;sleeping=false;return woke;}
 bool poll(uint32_t now,bool keepAwake){
  if(sleeping||keepAwake||uint32_t(now-lastInteraction)<sleepAfterMs)return false;
  sleeping=true;return true;
 }
};
