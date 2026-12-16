#pragma once
#include <cstdint>
#include <cstring>
namespace TouchWiFi {
struct Hit { enum Kind {None, Key, Page, Case, Erase, Show, Join, Back} kind=None; char value=0; };
inline Hit keyboard(int x,int y,unsigned page,bool upper){
 static const char* const rows[3][3]={{"qwertyuiop","asdfghjkl","zxcvbnm"},{"1234567890","@#$%&*-_+","!?.,:/="},{"[]{}()<>`~","^\\|;'\x22"," _,.-+?"}};
 const int starts[]={40,54,82};
 if(y>=112&&y<220){
  const int row=(y-112)/36,k=(x-starts[row])/28;
  const char* chars=rows[page%3][row];
  if(x>=starts[row]&&k>=0&&k<int(strlen(chars))){char c=chars[k];if(!page&&upper)c-=32;return {Hit::Key,c};}
 }
 if(y>=223&&y<256){
  if(x>=53&&x<113)return {Hit::Page};
  if(x>=114&&x<166)return {Hit::Case};
  if(x>=167&&x<222)return {Hit::Key,' '};
  if(x>=223&&x<306)return {Hit::Erase};
 }
 if(y>=264&&y<298){
  if(x>=64&&x<128)return {Hit::Show};
  if(x>=139&&x<291)return {Hit::Join};
 }
 if(y>=301&&y<334&&x>=103&&x<257)return {Hit::Back};
 return {};
}
inline bool validPassword(const char* p){
 const unsigned n=strlen(p);if(n<8||n>64)return false;
 for(unsigned i=0;i<n;i++){
  const unsigned char c=p[i];if(c<32||c>126)return false;
  if(n==64&&!((c>='0'&&c<='9')||(c>='A'&&c<='F')||(c>='a'&&c<='f')))return false;
 }
 return true;
}
}
