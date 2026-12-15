#pragma once
#include <cstdint>
// Round 360x360 quick settings layout; hit regions deliberately match visible tiles.
namespace QuickPanel {
enum class Action : uint8_t { None, Voice, Rotate, WiFi, Refresh, Back };
constexpr Action hit(int x,int y){
 if(x>=63&&x<=297&&y>=92&&y<=147)return Action::Voice;
 if(x>=55&&x<=305&&y>=155&&y<=210)return Action::Rotate;
 if(x>=69&&x<=291&&y>=218&&y<=273)return Action::WiFi;
 if(x>=92&&x<=268&&y>=278&&y<=306)return Action::Refresh;
 if(x>=110&&x<=250&&y>=311&&y<=333)return Action::Back;
 return Action::None;
}
}
