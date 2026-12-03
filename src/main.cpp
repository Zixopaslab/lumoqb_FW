#include <Arduino.h>
#include <WiFi.h>
#include <time.h>
#include "AiConfig.h"
#include "AiBoard.h"
#include "AiAudio.h"
#include "LumoLive.h"
#include "LumoStandbyPolicy.h"

AiBoard board;
AiMicrophone mic;
AiSpeaker speaker;
LumoLiveCube live;
LumoStandbyPolicy idle;
bool pendingTurn=false,wasSpeaking=false,listeningShown=false;
uint32_t wifiAttemptAt=0,tapPollAt=0;
const char* status="Starting";

static bool feed(const uint8_t* p,size_t n){return live.feed(p,n);}
static bool captureGate(){return live.capturePreparing();}
static int readReply(uint8_t* p,size_t n){return live.readPCM(p,n);}
static void serviceSpeaker(){speaker.update();}
static void disconnectConversation(){mic.stop();speaker.stop();live.cancel();pendingTurn=false;wasSpeaking=false;board.resetExpression();}

void setup(){
  Serial.begin(115200);board.begin();idle.enter(millis());
  Serial.printf("AI Assistance %s; GPT-Live with face expressions. Tap cube or press Enter.\n",AI_FIRMWARE_VERSION);
  WiFi.persistent(false);WiFi.mode(WIFI_STA);WiFi.setSleep(false);WiFi.setAutoReconnect(true);
  if(!strlen(AI_WIFI_SSID)||!strcmp(AI_WIFI_SSID,"YOUR_WIFI_NAME")){
    status="Edit local_config.h";return;
  }
  WiFi.begin(AI_WIFI_SSID,AI_WIFI_PASSWORD);wifiAttemptAt=millis();status="Connecting Wi-Fi";
  configTime(0,0,"pool.ntp.org","time.nist.gov");
}

void loop(){
  const uint32_t now=millis();
  // Join the microphone producer before the network FIFO can be destroyed.
  if(live.closing()){mic.stop();speaker.stop();board.resetExpression();pendingTurn=false;wasSpeaking=false;status=live.broken()?live.retryMessage():"Tap to talk";}
  live.service();speaker.update();
  FaceExpression requested;uint32_t expressionMs=0;
  if(live.takeExpression(requested,expressionMs)){
    live.expressionResult(board.setExpression(requested,expressionMs));
    Serial.printf("AI: face expression %u for %lu ms.\n",unsigned(requested),(unsigned long)expressionMs);
  }
  if(WiFi.status()!=WL_CONNECTED){
    if(live.active())disconnectConversation();
    if(strcmp(AI_WIFI_SSID,"YOUR_WIFI_NAME")&&strlen(AI_WIFI_SSID)&&now-wifiAttemptAt>=20000){WiFi.reconnect();wifiAttemptAt=now;}
  }else if(!live.active()&&!pendingTurn&&!live.broken())status=time(nullptr)<1700000000?"Synchronizing clock":"Tap to talk";

  bool tap=false;
  if(now-tapPollAt>=20){tapPollAt=now;tap=board.tapped();}
  while(Serial.available()){const int c=Serial.read();if(c=='\n')tap=true;}
  if(tap&&!speaker.busy()&&!mic.busy()&&!live.connecting()&&!live.thinking()){
    if(WiFi.status()!=WL_CONNECTED)status="Wi-Fi unavailable";
    else if(time(nullptr)<1700000000)status="Synchronizing clock";
    else if(!strlen(LUMO_AI_DEVICE_TOKEN))status="Set backend token";
    else if(live.ready()||live.start()){
      idle.touch(now);pendingTurn=true;status="Connecting Live";
    }else status=live.retryMessage();
  }
  if(pendingTurn&&live.ready()&&!mic.busy()&&!speaker.busy()){
    if(live.beginTurn()&&mic.start(feed,captureGate)){pendingTurn=false;listeningShown=false;status="Preparing microphone";}
    else{disconnectConversation();status="Audio start failed";}
  }
  if(mic.ready()&&live.captureReady()&&!listeningShown){listeningShown=true;status="Listening";Serial.println("AI: Listening on cube microphone.");}
  const int captured=mic.takeResult();
  if(captured){
    mic.stop();
    if(captured==1){live.finish();status="Thinking";Serial.println("AI: question complete; waiting for reply.");}
    else if(captured==2&&live.standby()){status="Live ready - tap";}
    else{disconnectConversation();status="Tap to retry";}
  }
  if(live.replyReady()&&!speaker.busy()){
    mic.stop();
    if(speaker.start(readReply)){live.markPlaying();status="Speaking";wasSpeaking=true;}
    else{disconnectConversation();status="Speaker start failed";}
  }
  if(wasSpeaking&&!speaker.busy()){
    wasSpeaking=false;
    if(speaker.successful()&&live.beginTurn()){
      idle.touch(now);listeningShown=false;
      if(mic.start(feed,captureGate))status="Preparing microphone";
      else{disconnectConversation();status="Microphone start failed";}
    }else{disconnectConversation();status="Tap to retry";}
  }
  const bool busy=pendingTurn||mic.busy()||speaker.busy()||live.audioBusy();
  if(idle.tick(now,busy)){disconnectConversation();status="Tap to talk";Serial.println("AI: 30-second idle cutoff; disconnected.");}
  board.draw(status,speaker.amplitude(),speaker.busy(),serviceSpeaker);
  delay(1);
}
