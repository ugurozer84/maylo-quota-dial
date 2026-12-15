#include <initializer_list>
#include "../MayloQuotaDial/Dial.h"
#include <cassert>
struct FakeLCD {
 int n=0,hit=-1;
 void fillRoundRect(int,int,int,int,int,uint16_t color){if(color==7){assert(hit==-1);hit=n;}n++;}
};
int main(){
 assert(Dial::nextFace(0,1,7,true)==1);
 assert(Dial::nextFace(1,1,7,true)==2);
 assert(Dial::nextFace(2,1,7,true)==4);
 assert(Dial::nextFace(4,1,7,true)==3);
 assert(Dial::nextFace(3,1,7,true)==0);
 assert(Dial::nextFace(3,-1,7,true)==4);
 assert(Dial::nextFace(2,1,7,false)==3);
 assert(Dial::nextFace(0,1,1,true)==4);
 assert(Dial::nextFace(4,1,1,true)==0);
 assert(Dial::nextFace(0,-1,1,false)==0);
 for(unsigned mask=1;mask<=7;mask++)for(bool h:{false,true}){
  const unsigned n=Dial::faceCount(mask,h);
  unsigned i=0;while(!Dial::faceEnabled(i,mask,h))++i;
  for(unsigned rank=0;rank<n;rank++){
   FakeLCD sc;Dial::indicators(sc,i,mask,274,7,2,h);
   assert(sc.n==int(n)&&sc.hit==int(rank));
   i=Dial::nextFace(i,1,mask,h);
  }
  assert(Dial::faceRank(i,mask,h)==0);
 }
}
