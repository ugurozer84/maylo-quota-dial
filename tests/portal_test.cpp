#include "../MayloQuotaDial/SetupPortal.h"
#include <cassert>

int main(){
 using Portal=MayloSetupPortal; using Event=Portal::Event;
 assert(Portal::validRelayHost("10.31.2.27"));
 assert(!Portal::validRelayHost("93.184.216.34"));
 assert(!Portal::validRelayHost("192.168.04.1"));
 assert(!Portal::validRelayHost("192.168.4.257"));
 assert(!Portal::validRelayHost("192.168.4.1/path"));
 assert(!Portal::validRelayHost("127.0.0.1"));
 assert(Portal::validNetwork({"Sample","abcdefgh",false}));
 assert(Portal::validNetwork({"Sample","",true}));
 assert(!Portal::validNetwork({"Sample","",false}));
 assert(!Portal::validNetwork({"","abcdefgh",false}));
 assert(!Portal::validNetwork({"Sample","1234",false}));
 assert(Portal::validToken("TEST_MOCK_NOT_A_REAL_SECRET_TOKEN"));
 assert(!Portal::validToken("Invalid containing spaces"));
 Portal p;int saves=0;
 auto save=+[](const Portal::Changes& c,void* context){
   assert(c.relayPort==8776);
   assert(c.providerMask==5);
#if defined(MAYLO_ENABLE_VOICE) && MAYLO_ENABLE_VOICE
   assert(c.voiceEnabled);
#else
   assert(!c.voiceEnabled); // A forged opt-in cannot enable voice on an ordinary build.
#endif
   assert(c.dwellSec[0]==7&&c.dwellSec[1]==5&&c.dwellSec[2]==6&&c.dwellSec[3]==12);
   assert(c.primary.ssid.empty()&&c.relayHost.empty());
   *static_cast<int*>(context)+=1;
   return true;
 };
 assert(!p.setProviderMask(0)); assert(p.setProviderMask(5));
 const uint16_t bad[]={71,5,6,12}, prior[]={7,5,6,12};
 assert(!p.setDwellSeconds(bad)); assert(p.setDwellSeconds(prior));
 assert(p.begin(save,&saves));auto& w=*WebServer::instance;
 assert(p.active()&&WiFi.current==WIFI_AP&&w.running);
 const String p1=p.passphrase(); assert(p1.length()==12);
 w.request("/",HTTP_GET);
 assert(w.code==200&&w.response.find(p1)==String::npos);
#if defined(MAYLO_ENABLE_VOICE) && MAYLO_ENABLE_VOICE
 assert(w.response.find("name='voice' value='1'>")!=String::npos);
 assert(w.response.find("name='voice' value='1' checked")==String::npos);
#else
 assert(w.response.find("name='voice'")==String::npos);
#endif
 assert(w.response.find("name='gemini' value=1 checked")!=String::npos);
 assert(w.response.find("name='claude' value=1 checked")==String::npos);
 assert(w.response.find("name='openai' value=1 checked")!=String::npos);
 assert(w.response.find("name='dwell_all' type=number min=3 max=60 step=1 inputmode=numeric required value=12")!=String::npos);
 const String key="name=csrf value=\"";
 auto at=w.response.find(key); assert(at!=String::npos);
 const String nonce=w.response.substr(at+key.length(),32);
 w.host="relay.example.invalid";
 w.request("/save",HTTP_POST,{{"csrf",nonce},{"port","8776"}});
 assert(w.code==403&&saves==0);
 w.host="192.168.4.1";w.peer.source=IPAddress(10,10,1,2);
 w.request("/save",HTTP_POST,{{"csrf",nonce},{"port","8776"}});
 assert(w.code==403&&saves==0);
 w.peer.source=IPAddress(192,168,4,3);
 w.request("/save",HTTP_POST,{{"csrf","invalid"},{"port","8776"}});
 assert(w.code==403&&saves==0);
 w.request("/save",HTTP_POST,{{"csrf",nonce},{"port","8776"}});
 assert(w.code==400&&saves==0);
 w.request("/save",HTTP_POST,{{"csrf",nonce},{"port","99"},{"gemini","1"},{"openai","1"}});
 assert(w.code==400&&saves==0);
 w.request("/save",HTTP_POST,{{"csrf",nonce},{"port","8776"},{"gemini","1"},{"openai","1"},{"dwell_g","7"},{"dwell_c","0"},{"dwell_o","6"},{"dwell_all","12"}});
 assert(w.code==400&&saves==0);
 w.request("/save",HTTP_POST,{{"csrf",nonce},{"port","8776"},{"gemini","1"},{"openai","1"},{"dwell_g","7"},{"dwell_c","5"},{"dwell_o","6"},{"dwell_all","12"},{"voice","1"}});
 assert(w.code==200&&saves==1&&p.active());
 testMilliseconds+=899;p.handle();assert(p.active());
 testMilliseconds++;p.handle();assert(!p.active()&&WiFi.current==WIFI_STA&&p.takeEvent()==Event::Saved);
 assert(p.begin(save,&saves)&&String(p.passphrase())==p1);
 w.request("/",HTTP_GET);
#if defined(MAYLO_ENABLE_VOICE) && MAYLO_ENABLE_VOICE
 assert(w.response.find("name='voice' value='1' checked")!=String::npos);
#else
 assert(w.response.find("name='voice'")==String::npos);
#endif
 testMilliseconds+=Portal::lifetimeMs;p.handle();
 assert(p.takeEvent()==Event::Expired&&!p.active());
 assert(!p.changeSetupPassword("weak"));
 assert(p.changeSetupPassword("FIXTUREONE12"));
 assert(p.begin(save,&saves)&&String(p.passphrase())=="FIXTUREONE12");
 assert(!p.changeSetupPassword("FIXTURETWO12"));p.cancel();
 assert(p.begin(save,&saves));p.cancel();assert(p.takeEvent()==Event::Cancelled&&!p.active());
 WiFi.accept=false;assert(!p.begin(save,&saves)&&p.takeEvent()==Event::StartFailed);
}
