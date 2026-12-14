#pragma once
#include "Arduino.h"
#include "WiFi.h"
#include <functional>
#include <map>
enum HTTPMethod { HTTP_GET, HTTP_POST };
struct MockClient{
 IPAddress source{192,168,4,2},destination{192,168,4,1};
 IPAddress remoteIP()const{return source;} IPAddress localIP()const{return destination;}
};
class WebServer{
 std::map<std::pair<String,HTTPMethod>,std::function<void()>> endpoints;
 std::function<void()> fallback_;
 std::map<String,String> fields_;
 public:
 static inline WebServer* instance=nullptr;
 MockClient peer;
 String host="192.168.4.1", response;
 int code=0;bool running=false;
 WebServer(IPAddress,int){instance=this;}
 void on(const char* path,HTTPMethod method,std::function<void()> fn){endpoints[{path,method}]=fn;}
 void onNotFound(std::function<void()> fn){fallback_=fn;}
 void begin(){running=true;} void stop(){running=false;} void handleClient(){}
 MockClient& client(){return peer;}
 String hostHeader(){return host;}
 String arg(const String& k){auto i=fields_.find(k);return i==fields_.end()?"":i->second;}
 size_t args()const{return fields_.size();}
 void sendHeader(const char*,const char*){}
 void send(int num,const char*,const String& message){code=num;response=message;}
 void request(const String& path, HTTPMethod method, std::map<String,String> fields={}){
  fields_=std::move(fields);auto i=endpoints.find({path,method}); if(i==endpoints.end())fallback_();else i->second();
 }
};
