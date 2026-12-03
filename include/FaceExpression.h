#pragma once
#include <stdint.h>
#include <string.h>

enum class FaceExpression:uint8_t { Neutral=0,Laugh=1,Wonder=2,Cry=3,Dizzy=4 };
inline bool parseFaceExpression(const char* name,FaceExpression& result){
  if(!name)return false;
  const char* names[]={"neutral","laugh","wonder","cry","dizzy"};
  for(unsigned i=0;i<5;i++)if(!strcmp(name,names[i])){result=static_cast<FaceExpression>(i);return true;}
  return false;
}
class FaceExpressionState {
  FaceExpression value=FaceExpression::Neutral;uint32_t started=0,duration=0;
public:
  bool set(FaceExpression expression,uint32_t ms,uint32_t now){
    if(static_cast<unsigned>(expression)>4||ms<1000||ms>12000)return false;
    value=expression;started=now;duration=ms;return true;
  }
  FaceExpression current(uint32_t now){if(duration&&uint32_t(now-started)>=duration)reset();return duration?value:FaceExpression::Neutral;}
  void reset(){value=FaceExpression::Neutral;duration=0;}
};
