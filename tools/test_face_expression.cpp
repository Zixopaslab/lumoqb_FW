#include "FaceExpression.h"
#include <assert.h>
#include <stdio.h>
int main(){
  FaceExpression value;assert(parseFaceExpression("laugh",value)&&value==FaceExpression::Laugh);
  assert(parseFaceExpression("wonder",value)&&value==FaceExpression::Wonder);
  assert(parseFaceExpression("cry",value)&&value==FaceExpression::Cry);
  assert(parseFaceExpression("dizzy",value)&&value==FaceExpression::Dizzy);
  assert(!parseFaceExpression(nullptr,value)&&!parseFaceExpression("restart",value));
  FaceExpressionState state;assert(state.current(0)==FaceExpression::Neutral);
  assert(!state.set(FaceExpression::Cry,999,0));assert(!state.set(FaceExpression::Cry,12001,0));
  assert(state.set(FaceExpression::Cry,1000,50));assert(state.current(1049)==FaceExpression::Cry);assert(state.current(1050)==FaceExpression::Neutral);assert(state.current(50)==FaceExpression::Neutral);
  assert(state.set(FaceExpression::Dizzy,8000,UINT32_MAX-100));assert(state.current(500)==FaceExpression::Dizzy);assert(state.current(8000)==FaceExpression::Neutral);
  assert(state.set(FaceExpression::Laugh,8000,0));state.reset();assert(state.current(1)==FaceExpression::Neutral);
  assert(!state.set(static_cast<FaceExpression>(99),8000,0));
  puts("PASS: expression names, duration limits, expiry, clock wrap and reset.");
}
