#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
struct String:std::string{
 using std::string::string; using std::string::operator=;
 String()=default;
 String(const std::string& s):std::string(s){}
 explicit String(uint16_t x):std::string(std::to_string(x)){}
};
#define F(a) a
inline uint32_t testMilliseconds=100;
inline uint32_t millis(){return testMilliseconds;}
