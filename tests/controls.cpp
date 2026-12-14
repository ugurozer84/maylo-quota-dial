#include "../MayloQuotaDial/Dial.h"
#include "../MayloQuotaDial/TouchGesture.h"
#include <cassert>

int main() {
  using G=TouchGesture;
  G g;
  assert(g.sample(true,180,180,100)==G::Started);
  assert(g.sample(true,183,179,3099)==G::None);
  assert(g.sample(true,183,179,3100)==G::ToggleHold);
  assert(g.sample(true,183,179,10099)==G::None);
  assert(g.sample(true,183,179,10100)==G::OpenSetup);
  assert(g.sample(true,182,180,10101)==G::None);
  assert(g.sample(false,0,0,10200)==G::None);
  assert(g.sample(true,180,180,10300)==G::Started);
  assert(g.sample(true,130,184,10400)==G::Next);
  assert(g.sample(false,0,0,10500)==G::None);
  assert(g.sample(true,180,180,10600)==G::Started);
  assert(g.sample(true,234,177,10700)==G::Previous);
  assert(g.sample(false,0,0,10800)==G::None);
  assert(g.sample(true,180,180,10900)==G::Started);
  assert(g.sample(false,0,0,11000)==G::Next);
  assert(Dial::providerCount(7)==3);
  assert(Dial::faceEnabled(3,3));
  assert(Dial::faceEnabled(3,5));
  assert(!Dial::faceEnabled(3,1));
  assert(Dial::nextFace(0,1,1)==0);
  assert(Dial::nextFace(0,1,5)==2);
  assert(Dial::nextFace(2,1,5)==3);
  assert(Dial::nextFace(3,1,5)==0);
  assert(Dial::nextFace(0,-1,5)==3);
}
