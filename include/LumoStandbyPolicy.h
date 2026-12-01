#pragma once
#include <stdint.h>

// Only a tap arms a paid session; visibility alone never starts one.
class LumoStandbyPolicy {
  static constexpr uint32_t idleMs=30000UL;
  bool visible=false,armed=false;
  uint32_t activityAt=0;
public:
  void enter(uint32_t){if(!visible){visible=true;armed=false;}}
  void leave(){visible=false;armed=false;}
  void touch(uint32_t now){visible=true;armed=true;activityAt=now;}
  bool tick(uint32_t now,bool conversationActive){
    if(!visible||!armed||conversationActive||uint32_t(now-activityAt)<idleMs)return false;
    armed=false;return true;
  }
  bool sleeping()const{return visible&&!armed;}
};
