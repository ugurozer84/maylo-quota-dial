#pragma once
#include <cstdint>
namespace WiFiPanel {
constexpr int count=5, left=52, right=308, top=82, height=31, step=34, setupY=262, setupH=36;
constexpr int back=-2, setup=-1, search=-3, none=0;
constexpr unsigned slotAt(uint8_t mask,unsigned row){
 for(unsigned i=0;i<count;i++)if(mask&(1u<<i)){if(!row)return i+1;--row;}
 return 0;
}
constexpr int hit(int x,int y,uint8_t mask){
 if(x>=left&&x<=right&&y>=top&&y<top+count*step){
  int dy=y-top;
  if(dy%step<height)return int(slotAt(mask,unsigned(dy/step)));
 }
 if(y>=setupY&&y<setupY+setupH){if(x>=65&&x<=176)return search;if(x>=184&&x<=295)return setup;}
 if(x>=126&&x<=234&&y>=305&&y<332)return back;
 return none;
}
constexpr unsigned nextSaved(unsigned current,uint8_t mask){
 for(unsigned i=0;i<count;i++){current=(current+1)%count;if(mask&(1u<<current))return current;}
 return current;
}
}
