#include "../MayloQuotaDial/Dial.h"
#include <vector>
#include <fstream>
#include <cstdlib>
#include <array>
struct Canvas {
 std::vector<uint16_t> pix=std::vector<uint16_t>(360*360);
 void px(int x,int y,uint16_t c){if(x>=0&&x<360&&y>=0&&y<360)pix[y*360+x]=c;}
 void fillScreen(uint16_t c){std::fill(pix.begin(),pix.end(),c);}
 void fillRect(int x,int y,int w,int h,uint16_t c){for(int v=y;v<y+h;v++)for(int u=x;u<x+w;u++)px(u,v,c);}
 void drawLine(int x,int y,int a,int b,uint16_t c){int dx=std::abs(a-x),dy=-std::abs(b-y),err=dx+dy;for(;;){px(x,y,c);if(x==a&&y==b)break;int d=2*err;if(d>=dy){err+=dy;x+=x<a?1:-1;}if(d<=dx){err+=dx;y+=y<b?1:-1;}}}
 void fillCircle(int x,int y,int r,uint16_t c){for(int v=-r;v<=r;v++){int w=int(std::sqrt(r*r-v*v));fillRect(x-w,y+v,2*w+1,1,c);}}
 void drawCircle(int x,int y,int r,uint16_t c){for(int i=0;i<128;i++){float a=i*6.2831853f/128;px(x+int(std::lround(r*std::cos(a))),y+int(std::lround(r*std::sin(a))),c);}}
 void fillRoundRect(int x,int y,int w,int h,int r,uint16_t c){
  fillRect(x+r,y,w-2*r,h,c);fillRect(x,y+r,w,h-2*r,c);
  for(int j=0;j<r;j++)for(int i=0;i<r;i++)if((i-r)*(i-r)+(j-r)*(j-r)<=r*r){px(x+i,y+j,c);px(x+w-1-i,y+j,c);px(x+i,y+h-1-j,c);px(x+w-1-i,y+h-1-j,c);}
 }
 static int edge(int ax,int ay,int bx,int by,int x,int y){return (x-ax)*(by-ay)-(y-ay)*(bx-ax);}
 void fillTriangle(int ax,int ay,int bx,int by,int cx,int cy,uint16_t c){
  for(int y=std::min(ay,std::min(by,cy));y<=std::max(ay,std::max(by,cy));y++)
  for(int x=std::min(ax,std::min(bx,cx));x<=std::max(ax,std::max(bx,cx));x++){
   int a=edge(ax,ay,bx,by,x,y),b=edge(bx,by,cx,cy,x,y),d=edge(cx,cy,ax,ay,x,y);
   if((a>=0&&b>=0&&d>=0)||(a<=0&&b<=0&&d<=0))px(x,y,c);}
 }
 void radialBackground(uint32_t edge,uint32_t inner,float alpha){
  for(int y=0;y<360;y++)for(int x=0;x<360;x++){
   int dx=x-180,dy=y-180;float r=std::sqrt(float(dx*dx+dy*dy));
   px(x,y,r<=178.f?Dial::c565(Dial::mix(0,Dial::mix(edge,inner,(180-int(r))/190.f),alpha)):0);
  }
 }
 void ppm(const char* path){std::ofstream f(path,std::ios::binary);f<<"P6\n360 360\n255\n";for(auto a:pix){unsigned char rgb[]={static_cast<unsigned char>(((a>>11)&31)*255/31),static_cast<unsigned char>(((a>>5)&63)*255/63),static_cast<unsigned char>((a&31)*255/31)};f.write(reinterpret_cast<const char*>(rgb),3);}}
};
int main(){
 Canvas c;char name[40];
 const Dial::Reading demo[]={Dial::demo(0),Dial::demo(1),Dial::demo(2)};
 int frame=0;
 for(int screen=0;screen<4;screen++){
   const unsigned dwell=screen==3?Dial::overviewDwell:Dial::dwell;
   for(unsigned tick=0;tick<dwell;tick+=100){
     if(screen==3)Dial::overview(c,demo,tick,"DEMO / MOCK DATA",false);
     else Dial::draw(c,screen,demo[screen],tick,"DEMO / MOCK DATA",false);
     std::snprintf(name,sizeof name,"frame%03d.ppm",frame++);c.ppm(name);
     if(tick==dwell/2){std::snprintf(name,sizeof name,"poster%d.ppm",screen);c.ppm(name);}
   }
 }
 Dial::overview(c,demo,1800,"DEMO / MOCK DATA",true,true,false,5);
 c.ppm("selected-two.ppm");
 Dial::draw(c,0,demo[0],1800,"DEMO / MOCK DATA",true,true,true,1);
 c.ppm("selected-one.ppm");
}
