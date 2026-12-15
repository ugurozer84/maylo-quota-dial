#include "../MayloQuotaDial/WiFiPanel.h"
#include "../MayloQuotaDial/QuickPanel.h"
#include "../MayloQuotaDial/TouchGesture.h"
#include <cassert>
int main(){
 TouchGesture g;
 assert(g.sample(true,180,60,100)==TouchGesture::Started);
 assert(g.sample(true,180,130,180)==TouchGesture::OpenQuick);
 assert(g.sample(false,180,130,260)==TouchGesture::None);
 assert(g.sample(true,180,240,320)==TouchGesture::Started);
 assert(g.sample(false,180,240,399)==TouchGesture::Next);
 assert(QuickPanel::hit(g.x0,g.y0)==QuickPanel::Action::WiFi);
 using namespace WiFiPanel;
 constexpr uint8_t sparse=0b10011;
 assert(hit(180,97,sparse)==1);
 assert(hit(180,131,sparse)==2);
 assert(hit(180,165,sparse)==5);
 assert(hit(180,199,sparse)==none);
 assert(hit(180,114,sparse)==none);
 assert(hit(40,95,sparse)==none);
 assert(hit(180,280,sparse)==setup);
 assert(hit(180,315,sparse)==back);
 assert(nextSaved(0,sparse)==1&&nextSaved(1,sparse)==4&&nextSaved(4,sparse)==0);
 TouchGesture h;
 assert(h.sample(true,180,180,500)==TouchGesture::Started);
 assert(h.sample(true,180,180,3500)==TouchGesture::ToggleHold);
 assert(h.sample(true,180,180,10500)==TouchGesture::OpenSetup);
}
