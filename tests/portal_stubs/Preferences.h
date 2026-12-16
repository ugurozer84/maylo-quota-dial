#pragma once
#include "Arduino.h"
#include <map>
class Preferences {
  inline static std::map<String,String> values;
  String ns;
public:
  bool begin(const char* name,bool){ns=name;return true;}
  void end(){}
  String getString(const char* key,const char* fallback) {
    auto it=values.find(ns+":"+key);
    return it==values.end()?String(fallback):it->second;
  }
  size_t putString(const char* key,const char* value){
    values[ns+":"+key]=value;return strlen(value);
  }
};
