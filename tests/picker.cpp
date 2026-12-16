#include "../MayloQuotaDial/WiFiPanel.h"
#include "../MayloQuotaDial/QuickPanel.h"
#include "../MayloQuotaDial/TouchGesture.h"
#include "../MayloQuotaDial/TouchWiFi.h"
#include <cassert>
#include <string>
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
 assert(hit(180,280,sparse)==none);
 assert(hit(120,280,sparse)==search);
 assert(hit(230,280,sparse)==setup);
 assert(hit(180,315,sparse)==back);
 assert(nextSaved(0,sparse)==1&&nextSaved(1,sparse)==4&&nextSaved(4,sparse)==0);
 assert(TouchWiFi::keyboard(41,114,0,false).value=='q');
 assert(TouchWiFi::keyboard(41,114,0,true).value=='Q');
 assert(TouchWiFi::keyboard(41,114,1,false).value=='1');
 assert(TouchWiFi::keyboard(41,114,2,false).value=='[');
 assert(TouchWiFi::keyboard(180,280,0,false).kind==TouchWiFi::Hit::Join);
 assert(TouchWiFi::validPassword("PASS-001"));
 assert(!TouchWiFi::validPassword("tooshrt"));
 assert(TouchWiFi::validPassword(std::string(64,'f').c_str()));
 assert(!TouchWiFi::validPassword(std::string(64,'z').c_str()));
 TouchGesture h;
 assert(h.sample(true,180,180,500)==TouchGesture::Started);
 assert(h.sample(true,180,180,3500)==TouchGesture::ToggleHold);
 assert(h.sample(true,180,180,10500)==TouchGesture::OpenSetup);
}
