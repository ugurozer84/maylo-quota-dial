#include "IdlePower.h"
#include <cassert>
int main(){IdlePower p;p.start(100);assert(!p.poll(600099,false));assert(!p.poll(600100,true));assert(p.poll(600100,false)&&p.sleeping);assert(!p.poll(700000,false));assert(p.interact(700002)&&!p.sleeping);assert(!p.interact(700100));assert(!p.poll(1300099,false));assert(p.poll(1300100,false));p.start(0xfffffff0u);assert(!p.poll(uint32_t(0xfffffff0u+599999u),false));assert(p.poll(uint32_t(0xfffffff0u+600000u),false));}
