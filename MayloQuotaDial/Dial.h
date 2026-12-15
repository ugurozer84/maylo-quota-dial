#pragma once
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdint>

namespace Dial {
struct Metric { int pct=-1; char label[12]=""; unsigned reset=0; };
struct Reading { Metric first, second; };
inline constexpr float pi=3.14159265f;
inline constexpr unsigned dwell=5000;
inline constexpr unsigned overviewDwell=8000;
inline constexpr unsigned fade=1150;
inline constexpr unsigned progressDuration=1720;
inline constexpr unsigned providerCount(uint8_t mask){mask&=7;return (mask&1?1:0)+(mask&2?1:0)+(mask&4?1:0);}
inline constexpr unsigned pageOrder[]={0,1,2,4,3}; // providers, optional server, then AI-only overview
inline constexpr bool faceEnabled(unsigned face,uint8_t mask,bool health=false){
 return face<3?(mask&(1u<<face))!=0:face==3?providerCount(mask)>=2:face==4&&health;
}
inline constexpr unsigned faceCount(uint8_t mask,bool health=false){
 return providerCount(mask)+(providerCount(mask)>=2?1u:0u)+(health?1u:0u);
}
inline constexpr unsigned nextFace(unsigned current,int direction,uint8_t mask,bool health=false){
 unsigned idx=0;
 while(idx<5&&pageOrder[idx]!=current)idx++;
 if(idx==5)idx=direction<0?0u:4u;
 for(unsigned i=0;i<5;i++){
  idx=(idx+(direction<0?4:1))%5;
  if(faceEnabled(pageOrder[idx],mask,health))return pageOrder[idx];
 }
 return current;
}
inline constexpr unsigned faceRank(unsigned face,uint8_t mask,bool health=false){
 unsigned n=0;for(auto id:pageOrder){if(id==face)return n;if(faceEnabled(id,mask,health))n++;}return n;
}
template<class C> void indicators(C& sc,unsigned face,uint8_t mask,int y,uint16_t active,uint16_t inactive,bool health=false){
 const unsigned count=faceCount(mask,health),rank=faceRank(face,mask,health);
 int left=180-(int(count)*16-6)/2;
 for(unsigned i=0;i<count;i++)sc.fillRoundRect(left+i*16,y,10,4,2,i==rank?active:inactive);
}
inline uint16_t c565(uint32_t c) {return ((c>>8)&0xF800)|((c>>5)&0x07E0)|((c>>3)&31);}
inline uint32_t mix(uint32_t a,uint32_t b,float t) {
  if(t<0)t=0; if(t>1)t=1;
  int r=(a>>16)&255,g=(a>>8)&255,h=a&255;
  r+=int((int((b>>16)&255)-r)*t);g+=int((int((b>>8)&255)-g)*t);h+=int((int(b&255)-h)*t);
  return (r<<16)|(g<<8)|h;
}
inline float ease(float x){if(x<=0)return 0;if(x>=1)return 1;return x*x*(3-2*x);}
inline const uint8_t* glyph(char c) {
 static constexpr char keys[]="ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:-+/% .";
 static constexpr uint8_t rows[][7]={
 {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},{30,17,17,17,17,17,30},
 {31,16,16,30,16,16,31},{31,16,16,30,16,16,16},{14,17,16,23,17,17,14},{17,17,17,31,17,17,17},
 {14,4,4,4,4,4,14},{7,2,2,2,2,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
 {17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},{30,17,17,30,16,16,16},
 {14,17,17,17,21,18,13},{30,17,17,30,20,18,17},{15,16,16,14,1,1,30},{31,4,4,4,4,4,4},
 {17,17,17,17,17,17,14},{17,17,17,17,17,10,4},{17,17,17,21,21,27,17},{17,17,10,4,10,17,17},
 {17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
 {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},{30,1,1,14,1,1,30},
 {2,6,10,18,31,2,2},{31,16,16,30,1,1,30},{14,16,16,30,17,17,14},{31,1,2,4,8,8,8},
 {14,17,17,14,17,17,14},{14,17,17,15,1,1,14},
 {0,4,4,0,4,4,0},{0,0,0,31,0,0,0},{0,4,4,31,4,4,0},{1,2,2,4,8,8,16},
 {17,2,4,4,8,16,17},{0,0,0,0,0,0,0},{0,0,0,0,0,12,12}};
 if(c>='a'&&c<='z')c-=32;
 const char *p=std::strchr(keys,c);
 return rows[p&&c?p-keys:41];
}
template<class C> void centered(C& screen,const char* text,int center,int y,int scale,int gap,uint16_t color){
 int len=int(std::strlen(text));int x=center-(len*(5*scale+gap)-gap)/2;
 for(int i=0;i<len;i++,x+=5*scale+gap){auto g=glyph(text[i]);for(int j=0;j<7;j++)for(int k=0;k<5;k++)if(g[j]&(16>>k))screen.fillRect(x+k*scale,y+j*scale,scale,scale,color);}
}
template<class C> void arc(C& s,int x,int y,int r,float from,float width,int weight,uint32_t a,uint32_t b,float shade=1){
 if(width<=0)return;int steps=int(std::ceil(width*r/1.20f));if(steps<1)steps=1;
 const float step=width/steps, stepC=std::cos(step),stepS=std::sin(step);
 float c=std::cos(from), sn=std::sin(from);
 for(int i=0;i<=steps;i++){
  float t=float(i)/steps;
  s.fillCircle(x+int(std::lround(c*r)),y+int(std::lround(sn*r)),weight,c565(mix(0,mix(a,b,t),shade)));
  const float nc=c*stepC-sn*stepS;sn=sn*stepC+c*stepS;c=nc;
 }
}
inline uint32_t rainbow(float f){
 constexpr uint32_t p[]={0x4285ff,0x74a3ff,0x9868e8,0xe772a0,0xfd7959,0xf8d558,0x60dda2};
 float pos=f*6;int i=int(pos);return i>=6?p[6]:mix(p[i],p[i+1],pos-i);
}
template<class C> void number(C& s,int pct,int cx,int y,uint16_t ink,uint16_t accent){
 if(pct<0){s.fillRoundRect(cx-19,y+24,38,6,3,ink);return;}
 char buf[5];std::snprintf(buf,sizeof buf,"%d",pct>100?100:pct);
 int n=int(std::strlen(buf)), pitch=40, x=cx-(n*pitch+18)/2;
 constexpr uint8_t pattern[]={0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};
 for(int i=0;i<n;i++,x+=pitch){
  auto bits=pattern[buf[i]-'0'];
  if(bits&1)s.fillRoundRect(x+5,y,26,5,2,ink);
  if(bits&2)s.fillRoundRect(x+30,y+4,5,22,2,ink);
  if(bits&4)s.fillRoundRect(x+30,y+29,5,22,2,ink);
  if(bits&8)s.fillRoundRect(x+5,y+50,26,5,2,ink);
  if(bits&16)s.fillRoundRect(x+1,y+29,5,22,2,ink);
  if(bits&32)s.fillRoundRect(x+1,y+4,5,22,2,ink);
  if(bits&64)s.fillRoundRect(x+5,y+25,26,5,2,ink);
 }
 s.drawLine(x+1,y+35,x+17,y+17,accent);s.drawLine(x+2,y+35,x+18,y+17,accent);
 s.drawCircle(x+4,y+20,3,accent);s.drawCircle(x+14,y+32,3,accent);
}
template<class C> void lockup(C& s,int kind,int x,int y,float light,uint32_t solid){
 if(kind==0){
  const int px[8]={0,3,12,4,0,-4,-12,-3},py[8]={-13,-4,0,4,13,4,0,-4};
  for(int i=0;i<8;i++)s.fillTriangle(x,y,x+px[i],y+py[i],x+px[(i+1)%8],y+py[(i+1)%8],c565(mix(0,rainbow(i/7.f),light)));
 }else if(kind==1){
  for(int i=0;i<12;i++){float a=i*pi/6.f,r=(i%3==0)?13.f:10.f;int dx=int(std::lround(std::cos(a)*r)),dy=int(std::lround(std::sin(a)*r));s.drawLine(x,y,x+dx,y+dy,c565(mix(0,solid,light)));s.fillCircle(x+dx,y+dy,1,c565(mix(0,solid,light)));}
 }else{
  for(int i=0;i<6;i++){float a=i*pi/3.f;int xx=x+int(std::lround(7.5*std::cos(a))),yy=y+int(std::lround(7.5*std::sin(a)));s.drawCircle(xx,yy,6,c565(mix(0,solid,light)));s.drawCircle(xx,yy,5,c565(mix(0,solid,light)));}
 }
}
inline void countdown(char* b,size_t n,unsigned sec) {
 if(!sec)std::snprintf(b,n,"");
 else if(sec>=86400)std::snprintf(b,n,"%ud %02uh",sec/86400,sec/3600%24);
 else if(sec>=3600)std::snprintf(b,n,"%uh %02um",sec/3600,sec/60%60);
 else std::snprintf(b,n,"%um", (sec+59)/60);
}
template<class C> void lockMark(C& s,int cx,int y,uint16_t color) {
 s.fillRoundRect(cx-6,y+6,12,9,2,color);
 s.drawLine(cx-4,y+6,cx-4,y+3,color);s.drawLine(cx+4,y+6,cx+4,y+3,color);
 s.drawLine(cx-4,y+3,cx-2,y,color);s.drawLine(cx+4,y+3,cx+2,y,color);s.drawLine(cx-2,y,cx+2,y,color);
}
template<class C> void draw(C& screen,int kind,const Reading& input,unsigned clock,const char* status,bool held,bool settled=false,bool locked=false,uint8_t mask=7,unsigned customDwell=0,bool showHealth=false){
 struct Palette{uint32_t edge,inner,track,soft,ink,a,b;const char* name;};
 constexpr Palette p[]={
  {0x071120,0x16294a,0x273958,0x9babca,0xe9f3ff,0x6bb2fc,0xc986ed,"GEMINI"},
  {0x1f1310,0x45261d,0x56372e,0xe6ad9a,0xffe2c9,0xf59c7a,0xfec491,"CLAUDE"},
  {0x06100f,0x122924,0x273a35,0x95b3a9,0xeefff8,0x36d7aa,0xa5f4d6,"OPENAI"}
 };
 const auto& q=p[kind];float alpha=held?1.f:(settled?1.f:ease(float(clock)/fade))*ease(float(int(customDwell?customDwell:dwell)-int(clock))/fade);
 float progress=held||settled?1.f:ease(float(clock)/progressDuration);
 screen.radialBackground(q.edge,q.inner,alpha);
 for(int i=0;i<60;i++){float a=i*pi/30;int r0=i%5==0?163:168;uint16_t c=c565(mix(0,q.soft,(i%5==0?.68f:.25f)*alpha));
 screen.drawLine(180+int(r0*std::cos(a)),180+int(r0*std::sin(a)),180+int(173*std::cos(a)),180+int(173*std::sin(a)),c);}
 float s=pi*.77f, span=pi*1.46f;
 arc(screen,180,180,147,s,span,kind==0?5:3,q.track,q.track,alpha);
 if(kind!=0)arc(screen,180,180,136,s,span,2,q.track,q.track,alpha);
 if(input.first.pct>=0){float w=span*input.first.pct/100.f*progress;
   if(w>0&&kind==0){for(int i=0;i<12;i++)arc(screen,180,180,147,s+w*i/12,w/12,5,rainbow(float(i)/12),rainbow(float(i+1)/12),alpha);}
   else arc(screen,180,180,147,s,w,3,q.a,q.b,alpha);
 }
 if(kind!=0&&input.second.pct>=0)arc(screen,180,180,136,s,span*input.second.pct/100.f*progress,2,q.b,q.a,alpha*.85f);
 if(locked)lockMark(screen,180,47,c565(q.a));
 lockup(screen,kind,180,86,alpha,q.a);
 centered(screen,q.name,180,106,2,3,c565(mix(0,q.ink,alpha)));
 number(screen,input.first.pct,180,143,c565(mix(0,q.ink,alpha)),c565(mix(0,q.a,alpha)));
 char rem[16],a[42],b[42];countdown(rem,sizeof rem,input.first.reset);
 std::snprintf(a,sizeof a,"%s%s%s",input.first.label,rem[0]?" / ":"",rem);
 if(!a[0])std::snprintf(a,sizeof a,"NO QUOTA DATA");
 centered(screen,a,180,207,1,2,c565(mix(0,q.soft,alpha)));
 countdown(rem,sizeof rem,input.second.reset);
 if(input.second.pct>=0)std::snprintf(b,sizeof b,"%s %d%%%s%s",input.second.label,input.second.pct,rem[0]?" / ":"",rem);
 else if(input.second.label[0])std::snprintf(b,sizeof b,"%s / -",input.second.label);
 else b[0]=0;
 if(kind!=0&&b[0])centered(screen,b,180,234,1,2,c565(mix(0,q.b,alpha)));
 indicators(screen,kind,mask,265,c565(mix(0,q.a,alpha)),c565(mix(0,q.track,alpha)),showHealth);
 centered(screen,status,180,284,1,2,c565(mix(0,q.soft,.85f*alpha)));
}
template<class C> void overview(C& sc,const Reading (&r)[3],unsigned clock,const char* status,bool held,bool settled=false,bool locked=false,uint8_t mask=7,unsigned customDwell=0,bool showHealth=false){
 float alpha=held?1.f:(settled?1.f:ease(float(clock)/fade))*ease(float(int(customDwell?customDwell:overviewDwell)-int(clock))/fade);
 float progress=held||settled?1.f:ease(float(clock)/progressDuration);
 uint32_t colors[]={0x6bb2fc,0xf59c7a,0x36d7aa};
 uint32_t secondary[]={0xc986ed,0xfec491,0xa5f4d6};
 const char* names[]={"GEMINI","CLAUDE","OPENAI"};
 sc.radialBackground(0x061017,0x14232c,alpha);
 if(locked)lockMark(sc,180,34,c565(0xa5f4d6));
 centered(sc,"AI OVERVIEW",180,57,2,2,c565(mix(0,0xeef6f5,alpha)));
 centered(sc,"REMAINING QUOTA",180,79,1,1,c565(mix(0,0x8fa6af,alpha)));
 int column=0;unsigned count=providerCount(mask);
 for(int k=0;k<3;k++){
  if(!(mask&(1u<<k)))continue;
  int cx=count==2?115+column*130:86+column*94;column++;
  lockup(sc,k,cx,105,alpha,colors[k]);
  centered(sc,names[k],cx,123,1,1,c565(mix(0,colors[k],alpha)));
  for(int j=0;j<(k==0?1:2);j++){
   const auto& w=j?r[k].second:r[k].first;
   int x=k==0?cx:cx+(j?10:-10),barW=k==0?26:14,barH=104,top=151;
   sc.fillRoundRect(x-barW/2,top,barW,barH,5,c565(mix(0,0x263842,alpha)));
   if(w.pct>=0){int h=int(barH*w.pct/100.f*progress);if(h>0)sc.fillRoundRect(x-barW/2,top+barH-h,barW,h,(h/2<5?h/2:5),c565(mix(0,j?secondary[k]:colors[k],alpha)));}
   char b[8];if(w.pct>=0)std::snprintf(b,sizeof b,"%d%%",w.pct);else std::snprintf(b,sizeof b,"--");
   centered(sc,b,x,140,1,0,c565(mix(0,0xeef6f5,alpha)));
   const char* label=w.label[0]?w.label:"--";
   // Preserve actual window categories; abbreviate only for the compact face.
   if(std::strstr(label,"WEEK"))label="WK";else if(std::strstr(label,"MONTH"))label=k==0?"MONTH":"MO";else if(std::strstr(label,"5H"))label="5H";else if(std::strstr(label,"QUOTA"))label="Q";else if(std::strstr(label,"SESSION"))label="SES";else if(std::strlen(label)>3)label="Q";
   centered(sc,label,x,261,1,1,c565(mix(0,0x8fa6af,alpha)));
  }
 }
 indicators(sc,3,mask,284,c565(mix(0,0xeef6f5,alpha)),c565(mix(0,0x344650,alpha)),showHealth);
 centered(sc,status,180,301,1,1,c565(mix(0,0x8fa6af,alpha)));
}
inline Reading demo(int kind){
 if(kind==0)return {{73,"MONTH",1212000},{-1,"",0}};
 if(kind==1)return {{58,"5H LEFT",4320},{83,"WEEK",435600}};
 return {{91,"5H LEFT",12120},{64,"WEEK",302400}};
}
}
