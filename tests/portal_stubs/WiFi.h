#pragma once
#include <array>
#include <cstdint>
class IPAddress{
 std::array<uint8_t,4> value_;
 public:
 IPAddress(uint8_t a,uint8_t b,uint8_t c,uint8_t d):value_{a,b,c,d}{}
 uint8_t operator[](size_t i)const{return value_[i];}
 bool operator!=(const IPAddress& ip)const{return value_!=ip.value_;}
};
enum wifi_mode_t { WIFI_OFF, WIFI_STA, WIFI_AP, WIFI_AP_STA };
enum {WIFI_AUTH_WPA2_PSK,WIFI_CIPHER_TYPE_CCMP};
struct MockWiFi{
 wifi_mode_t current=WIFI_STA; bool accept=true;
 bool mode(wifi_mode_t m){current=m;return accept;}
 wifi_mode_t getMode()const{return current;}
 bool disconnect(bool,bool){return true;}
 bool softAPConfig(IPAddress,IPAddress,IPAddress){return true;}
 bool softAP(const char*,const char*,int,int,int,bool,int,int){return true;}
 bool softAPdisconnect(bool){return true;}
};
inline MockWiFi WiFi;
