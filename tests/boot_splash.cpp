#include "../MayloQuotaDial/BootSplash.h"
#include <cassert>
#include <string>

struct MockDisplay {
 int widthCalls=0, dots=0, glyphPixels=0, cursorX=0,cursorY=0;
 std::string caption;
 void radialBackground(uint32_t,uint32_t,float){++widthCalls;}
 void fillCircle(int,int,int,uint16_t){++dots;}
 void fillRect(int,int,int,int,uint16_t){++glyphPixels;}
 void setTextSize(int size){assert(size==1);}
 void setTextColor(uint16_t) {}
 void setCursor(int x,int y){cursorX=x;cursorY=y;}
 void print(const char* text){caption=text;}
};
int main(){
 MockDisplay screen;
 BootSplash::draw(screen);
 assert(screen.widthCalls==1&&screen.dots>0&&screen.glyphPixels>0);
#if defined(EXPECT_CUSTOM_LABEL)
 assert(screen.caption=="YOUR LABEL");
 assert(screen.cursorX==150&&screen.cursorY==230);
#else
 assert(screen.caption.empty());
#endif
}
