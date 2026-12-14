#pragma once
#include "Dial.h"
#if __has_include("LocalBrand.h")
#include "LocalBrand.h"
#endif
#ifndef MAYLO_BOOT_LABEL
#define MAYLO_BOOT_LABEL ""
#endif
namespace BootSplash {
template<class C> void draw(C& screen){
 screen.radialBackground(0x061017,0x19343c,1.f);
 Dial::arc(screen,180,180,135,-Dial::pi*.4f,Dial::pi*.8f,2,0x3b9ca8,0x67dec2);
 Dial::arc(screen,180,180,135,Dial::pi*.6f,Dial::pi*.8f,2,0x67dec2,0x3b9ca8);
 Dial::centered(screen,"MAYLO",180,145,4,4,Dial::c565(0xe7faf7));
 Dial::centered(screen,"QUOTA DIAL",180,191,1,3,Dial::c565(0x7ab2b2));
 const char* label=MAYLO_BOOT_LABEL;
 if(label&&*label){
  screen.setTextSize(1);screen.setTextColor(Dial::c565(0x9abcbc));
  screen.setCursor(180-int(strlen(label)*6)/2,230);screen.print(label);
 }
}
}
