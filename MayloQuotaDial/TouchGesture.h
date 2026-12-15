#pragma once
#include <cstdint>
#include <cstdlib>

// CST816 touch samples are already converted into the display coordinate space.
struct TouchGesture {
 enum Event{None,Started,Next,Previous,ToggleHold,OpenSetup,OpenQuick,CloseQuick};
 bool down=false, handled=false, holdSent=false;
 int x0=0,y0=0,maxMove=0;
 uint32_t start=0,lastContact=0;
 Event sample(bool contact,int x,int y,uint32_t now) {
  if(contact) {
   if(!down){down=true;handled=false;holdSent=false;x0=x;y0=y;maxMove=0;start=lastContact=now;return Started;}
   lastContact=now;
   int dx=x-x0,dy=y-y0,ax=std::abs(dx),ay=std::abs(dy);
   if(ax>maxMove)maxMove=ax;if(ay>maxMove)maxMove=ay;
   if(handled)return None;
   if(!holdSent&&ay>=48&&ay>ax+12){if(dy>0&&y0<=98){handled=true;return OpenQuick;}if(dy<0){handled=true;return CloseQuick;}}
   if(!holdSent&&ax>=45 && ax>ay+12){handled=true;return dx<0?Next:Previous;}
   if(maxMove<=24 && now-start>=10000){handled=true;return OpenSetup;}
   if(!holdSent&&maxMove<=24 && now-start>=3000){holdSent=true;return ToggleHold;}
   return None;
  }
  if(!down||now-lastContact<65)return None;
  down=false;
  if(!handled&&!holdSent&&maxMove<=24&&now-start<500)return Next;
  return None;
 }
};
