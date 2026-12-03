#pragma once
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>
#include <mbedtls/sha1.h>
#include <mbedtls/base64.h>
#include "LumoPcmQueue.h"
#include <ArduinoJson.h>
#include "BackendCA.h"
#include "AiConfig.h"
#include "FaceExpression.h"
#include <atomic>

static std::atomic<size_t> lumoLastAllocationFailure{0};
static void lumoRecordAllocationFailure(size_t size,uint32_t,const char*){lumoLastAllocationFailure.store(size,std::memory_order_relaxed);}

// One verified socket and one bounded queue, changing direction only after
// capture is drained. This original-board trial deliberately takes turns.
class LumoLiveCube {
  enum Phase{Off,Connecting,Ready,Starting,Capture,Waiting,Reply,Parking};
  std::atomic<int> phase{Off};
  std::atomic<bool> stopping{false},failed{false},workerDone{true},listenRequested{false},captureFinished{false},replyEnded{false},playable{false},delivered{false};
  std::atomic<size_t> credit{0};
  std::atomic<uint32_t> firstPcmAt{0};
  std::atomic<uint32_t> retryAfter{0};
  std::atomic<bool> standbyRequested{false},releaseFifo{false};
  std::atomic<int> failureKind{0}; // 1: session ended; 2: daily quota.
  std::atomic<int> expressionState{0}; // 0 free, 1 main-loop request, 2 acknowledgement.
  char expressionId[33]={};FaceExpression requestedExpression=FaceExpression::Neutral;
  uint32_t expressionDuration=0;bool expressionAccepted=false;
  WiFiClientSecure* client=nullptr;LumoPcmQueue* fifo=nullptr;
  bool reading=false,refilling=false,statsPrinted=false;
  uint32_t refillAt=0,refillWaitMs=0;unsigned refillCount=0;
  uint32_t opened=0,turnAt=0,committedAt=0,pingAt=0,pongAt=0;
  uint8_t header[4]={},opcode=0;size_t headerUsed=0,length=0,used=0;
  uint8_t incoming[1024]={};String host;
  void fault(const char* reason){
    if(!failed){
      failureKind=!strcmp(reason,"limit")?2:(!strcmp(reason,"session_expired")||!strcmp(reason,"session ended"))?1:0;
      retryAfter=millis()+2000;
      if(failureKind==2){const time_t utc=time(nullptr);retryAfter=millis()+uint32_t(86400-(utc%86400))*1000UL;}
      Serial.printf("Lumo Live: %s; tap again to reconnect Live after cleanup.\n",reason);
    }
    failed=true;stopping=true;
  }
  bool send(uint8_t op,const uint8_t* data,size_t n){
    if(n>960)return false;uint8_t packet[968],mask[4];esp_fill_random(mask,4);size_t at=0;
    packet[at++]=0x80|op;if(n<126)packet[at++]=0x80|n;else{packet[at++]=0xfe;packet[at++]=n>>8;packet[at++]=n;}
    memcpy(packet+at,mask,4);at+=4;for(size_t i=0;i<n;i++)packet[at+i]=data[i]^mask[i%4];
    return client->write(packet,at+n)==at+n;
  }
  bool text(const char* data){return send(1,reinterpret_cast<const uint8_t*>(data),strlen(data));}
  bool handshake(){
    client->setCACert(LUMO_AI_SERVER_CA);client->setHandshakeTimeout(15);client->setTimeout(2);
    lumoLastAllocationFailure=0;
    if(!client->connect(host.c_str(),443,15000)){
      char detail[1];const int code=client->lastError(detail,sizeof(detail));
      Serial.printf("Lumo Live: TLS failed (%d), UTC %lld; heap %u, largest %u, last failed allocation %u.\n",code,(long long)time(nullptr),ESP.getFreeHeap(),ESP.getMaxAllocHeap(),unsigned(lumoLastAllocationFailure.load()));return false;
    }client->setNoDelay(true);
    uint8_t nonce[16],digest[20];unsigned char key[32],expected[32];size_t n=0;esp_fill_random(nonce,16);
    mbedtls_base64_encode(key,sizeof(key),&n,nonce,16);key[n]=0;
    const String seed=String(reinterpret_cast<char*>(key))+"258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    mbedtls_sha1_ret(reinterpret_cast<const uint8_t*>(seed.c_str()),seed.length(),digest);
    mbedtls_base64_encode(expected,sizeof(expected),&n,digest,20);expected[n]=0;
    const String request=String("GET /api/lumo-live-cube HTTP/1.1\r\nHost: ")+host+"\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nX-Lumo-Expressions: 1\r\nSec-WebSocket-Key: "+reinterpret_cast<char*>(key)+"\r\nAuthorization: Bearer "+LUMO_AI_DEVICE_TOKEN+"\r\n\r\n";
    if(client->write(reinterpret_cast<const uint8_t*>(request.c_str()),request.length())!=request.length())return false;
    String line;bool status=false,upgrade=false,connection=false,accept=false;size_t bytes=0;const uint32_t at=millis();
    while(!stopping&&millis()-at<15000&&bytes<4096){
      if(client->available()<=0){if(!client->connected())return false;vTaskDelay(1);continue;}
      const int c=client->read();if(c<0)continue;++bytes;
      if(c!='\n'){if(line.length()>=1024)return false;line+=char(c);continue;}line.trim();
      if(!status){if(!line.startsWith("HTTP/1.1 101 "))return false;status=true;}
      else if(!line.length())return upgrade&&connection&&accept;
      else{const int colon=line.indexOf(':');if(colon<0)return false;String name=line.substring(0,colon),value=line.substring(colon+1);name.toLowerCase();value.trim();
        if(name=="sec-websocket-accept")accept=value==reinterpret_cast<char*>(expected);
        else{value.toLowerCase();if(name=="upgrade")upgrade=value=="websocket";if(name=="connection")connection=value.indexOf("upgrade")>=0;}}
      line="";
    }return false;
  }
  void message(){
    if(opcode==2){
      if(phase!=Reply||length%2||fifo->push(incoming,length)!=length){fault("reply buffer overflow");return;}
      if(!firstPcmAt)firstPcmAt=millis();
      if(fifo->size()>=6144)playable=true;return;
    }
    if(opcode==9){if(!send(10,incoming,length))fault("pong failed");return;}
    if(opcode==10)return;if(opcode==8){fault("server closed session");return;}
    incoming[length]=0;StaticJsonDocument<768> doc;
    if(deserializeJson(doc,incoming)){fault("invalid server message");return;}const char* type=doc["type"]|"";
    if(!strcmp(type,"expression")){
      const char* id=doc["id"]|"";FaceExpression value;
      const uint32_t duration=doc["durationMs"]|0UL;
      if(expressionState.load()!=0||strlen(id)!=32||strspn(id,"0123456789abcdef")!=32||!doc["durationMs"].is<uint32_t>()||duration<1000||duration>12000||!parseFaceExpression(doc["name"]|"",value)){fault("invalid expression request");return;}
      strlcpy(expressionId,id,sizeof(expressionId));requestedExpression=value;expressionDuration=duration;expressionState.store(1);return;
    }
    if(!strcmp(type,"ready")&&phase==Connecting){phase=Ready;Serial.printf("Lumo Live: model ready in %lu ms; heap %u, largest %u.\n",(unsigned long)(millis()-opened),ESP.getFreeHeap(),ESP.getMaxAllocHeap());}
    else if(!strcmp(type,"standby")&&phase==Parking){releaseFifo=true;phase=Ready;Serial.println("Lumo Live: ready in standby; provider input muted.");}
    else if(!strcmp(type,"listening")&&phase==Starting)phase=Capture;
    else if(!strcmp(type,"reply_start")&&phase==Waiting){phase=Reply;Serial.printf("Lumo Live: first audio %lu ms after pause.\n",(unsigned long)(millis()-committedAt));}
    else if(!strcmp(type,"reply_end")&&phase==Reply){replyEnded=true;playable=true;Serial.println("Lumo Live: relay quiet window reached; draining playback.");}
    else if(!strcmp(type,"pong")){pongAt=millis();return;}
    else if(!strcmp(type,"error")){const char* code=doc["code"]|"unknown";Serial.printf("Lumo Live backend: %s.\n",code);fault(code);}
    else fault("unexpected server event");
  }
  void poll(){
    for(unsigned budget=0;budget<6144&&!stopping&&client->available()>0;){
      if(reading&&used<length){
        const size_t n=min(length-used,min(size_t(client->available()),size_t(6144-budget)));
        const int got=client->read(incoming+used,n);if(got<0){fault("socket read failed");return;}if(!got)break;used+=got;budget+=got;
      }else if(!reading){
        const int c=client->read();if(c<0)break;++budget;header[headerUsed++]=uint8_t(c);
        if(headerUsed<2)continue;
        if(headerUsed==2){if((header[0]&0xf0)!=0x80||(header[1]&0x80)){fault("unsupported frame");return;}opcode=header[0]&15;length=header[1]&127;if(length==127){fault("frame too large");return;}if(length==126)continue;}
        else{if(headerUsed<4)continue;length=size_t(header[2])*256+header[3];}
        if(length>=sizeof(incoming)||(opcode>=8&&length>125)||(opcode!=1&&opcode!=2&&opcode!=8&&opcode!=9&&opcode!=10)){fault("invalid frame");return;}
        reading=true;used=0;
      }
      if(reading&&used==length){message();reading=false;headerUsed=used=0;}
    }
    if(!stopping&&!client->connected())fault("socket disconnected");
  }
  static void network(void* arg){
    auto& self=*static_cast<LumoLiveCube*>(arg);
    if(!self.handshake())self.fault("verified WebSocket handshake failed");
    self.pingAt=self.pongAt=millis();
    // TLS needs two large contiguous record buffers. Allocate the audio FIFO
    // afterward so reconnecting on a fragmented heap does not split those
    // blocks before mbedtls_ssl_setup can claim them.
    if(!self.stopping)Serial.printf("Lumo Live: TLS ready; audio queue deferred until tap; heap %u, largest %u.\n",ESP.getFreeHeap(),ESP.getMaxAllocHeap());
    while(!self.stopping){
      self.poll();if(self.stopping)break;
      if(self.expressionState.load()==2){
        char reply[112];snprintf(reply,sizeof(reply),"{\"type\":\"expression_result\",\"id\":\"%s\",\"ok\":%s}",self.expressionId,self.expressionAccepted?"true":"false");
        if(!self.text(reply)){self.fault("expression acknowledgement failed");break;}self.expressionState.store(0);
      }
      if(millis()-self.pingAt>=10000){self.pingAt=millis();if(!self.text("{\"type\":\"ping\"}")){self.fault("keepalive failed");break;}}
      if(millis()-self.pongAt>=30000){self.fault("keepalive timeout");break;}
      if(self.standbyRequested.exchange(false)){
        self.fifo->reset();self.credit=0;self.replyEnded=false;self.phase=Parking;
        if(!self.text("{\"type\":\"standby\"}")){self.fault("standby failed");break;}
      }
      if(self.listenRequested.exchange(false)&&!self.text("{\"type\":\"listen\"}")){self.fault("listen failed");break;}
      if(self.phase==Capture){
        const size_t n=self.fifo->size()&~size_t(1);
        if(n>=960||(self.captureFinished&&n)){uint8_t pcm[960];const size_t got=self.fifo->pop(pcm,min(n,sizeof(pcm)));if(!self.send(2,pcm,got)){self.fault("microphone send failed");break;}}
        else if(self.captureFinished&&!n){self.phase=Waiting;if(!self.text("{\"type\":\"commit\"}")){self.fault("commit failed");break;}}
      }
      // Match a 30 ms audio packet instead of emitting one tiny TLS record
      // for each 4-8 ms speaker read. Flush the final remainder at reply end.
      if(self.credit.load()>=960||self.replyEnded){
        const size_t granted=self.credit.exchange(0);
        if(granted){char msg[64];snprintf(msg,sizeof(msg),"{\"type\":\"credit\",\"bytes\":%u}",unsigned(granted));if(!self.text(msg)){self.fault("credit send failed");break;}}
      }
      if(WiFi.status()!=WL_CONNECTED){self.fault("WiFi disconnected");break;}
      if(millis()-self.opened>180000){self.fault("session_expired");break;}
      if(self.phase==Ready&&millis()-self.opened>165000){self.fault("session_expired");break;}
      if(self.phase==Connecting&&millis()-self.opened>25000){self.fault("model timeout");break;}
      if(self.phase==Starting&&millis()-self.turnAt>10000){self.fault("listen_timeout");break;}
      if(self.phase==Parking&&millis()-self.turnAt>10000){self.fault("standby_timeout");break;}
      if((self.phase==Waiting||(self.phase==Reply&&!self.delivered))&&millis()-self.committedAt>30000){self.fault("reply_timeout");break;}
      vTaskDelay(1);
    }
    if(self.client->connected())self.text("{\"type\":\"close\"}");self.client->stop();self.workerDone=true;vTaskDelete(nullptr);
  }
public:
  bool takeExpression(FaceExpression& value,uint32_t& duration){
    if(stopping||expressionState.load()!=1)return false;value=requestedExpression;duration=expressionDuration;return true;
  }
  void expressionResult(bool ok){if(expressionState.load()==1){expressionAccepted=ok;expressionState.store(2);}}
  bool available()const{return strlen(LUMO_AI_DEVICE_TOKEN)>0;}
  const char* retryMessage()const{
    if(failureKind==2)return "Live limit reached - try later";
    if(failureKind==1)return "Live session ended - tap again";
    return "Live unavailable - tap to retry";
  }
  bool active()const{return client!=nullptr;}
  bool audioBusy()const{return active()&&(phase!=Ready||fifo!=nullptr);}
  bool retryAllowed()const{return !retryAfter||int32_t(retryAfter.load()-millis())<=0;}
  bool closing()const{return stopping;}
  bool broken()const{return failed;}
  bool ready()const{return phase==Ready&&!stopping;}
  bool captureReady()const{return phase==Capture&&!stopping&&!captureFinished;}
  bool capturePreparing()const{return (phase==Starting||phase==Capture)&&!stopping&&!captureFinished;}
  bool replyReady()const{
    // Normal replies start with 192 ms in reserve. A genuinely short reply
    // may start after 250 ms rather than waiting for the relay's quiet timer.
    return phase==Reply&&!delivered&&!stopping&&(playable||
      (firstPcmAt&&millis()-firstPcmAt.load()>=250&&fifo->size()>=1024));
  }
  void markPlaying(){delivered=true;Serial.printf("Lumo Live: playback starts with %u buffered bytes.\n",unsigned(fifo->size()));}
  void cancel(){stopping=true;}
  void stopForRetry(){fault("live audio unavailable");}
  // Caller joins the microphone producer before handing its FIFO back.
  bool standby(){if(stopping||phase!=Capture)return false;turnAt=millis();standbyRequested=true;return true;}
  bool thinking()const{return phase==Waiting;}
  bool connecting()const{return phase==Connecting||phase==Starting;}
  void service(){
    if(!stopping&&phase==Ready&&releaseFifo.exchange(false)&&fifo){delete fifo;fifo=nullptr;}
    if(!stopping||!workerDone)return;
    if(client){client->stop();delete client;client=nullptr;}
    if(fifo){delete fifo;fifo=nullptr;}phase=Off;
  }
  bool start(){
    service();if(active())return !stopping&&!failed;
    if(!available()||!retryAllowed()||WiFi.status()!=WL_CONNECTED||time(nullptr)<1700000000||!strlen(LUMO_AI_SERVER_CA))return false;
    const String base=LUMO_AI_BASE_URL;if(!base.startsWith("https://"))return false;host=base.substring(8);if(host.indexOf('/')>=0||host.indexOf('@')>=0||host.indexOf(':')>=0)return false;
    WiFi.scanDelete();
    static bool allocationHook=false;
    if(!allocationHook)allocationHook=heap_caps_register_failed_alloc_callback(lumoRecordAllocationFailure)==ESP_OK;
    failed=false;failureKind=0;retryAfter=0;standbyRequested=releaseFifo=false;expressionState=0;
    client=new(std::nothrow) WiFiClientSecure;workerDone=true;
    stopping=false;failed=false;captureFinished=false;replyEnded=false;playable=false;delivered=false;credit=0;firstPcmAt=0;refilling=statsPrinted=false;refillWaitMs=refillCount=0;headerUsed=used=0;reading=false;phase=Connecting;opened=millis();
    if(!client){fault("TLS client unavailable");service();return false;}workerDone=false;
    if(xTaskCreatePinnedToCore(network,"lumo-live-cube",8192,this,1,nullptr,0)!=pdPASS){workerDone=true;fault("network worker unavailable");service();return false;}
    Serial.printf("Lumo Live: connecting; heap %u, largest %u.\n",ESP.getFreeHeap(),ESP.getMaxAllocHeap());return true;
  }
  bool beginTurn(){
    if(stopping||!(phase==Ready||(phase==Reply&&replyEnded&&fifo->size()==0)))return false;
    if(releaseFifo)return false;
    if(!fifo)fifo=LumoPcmQueue::create();
    if(!fifo){fault("audio buffer unavailable");return false;}
    fifo->reset();credit=0;firstPcmAt=0;refilling=statsPrinted=false;refillWaitMs=refillCount=0;captureFinished=false;replyEnded=false;playable=false;delivered=false;turnAt=millis();phase=Starting;listenRequested=true;return true;
  }
  bool feed(const uint8_t* pcm,size_t n){
    if(!capturePreparing()||!fifo||n%2)return false;
    const uint32_t at=millis();
    do{if(fifo->push(pcm,n)==n)return true;if(!capturePreparing())return false;vTaskDelay(1);}while(millis()-at<25);
    fault("upload congested");return false;
  }
  void finish(){committedAt=millis();captureFinished=true;}
  int readPCM(uint8_t* pcm,size_t n){
    if(stopping||failed)return -1;const size_t available=fifo->size()&~size_t(1);
    if(!available){
      if(!refilling){refilling=true;refillAt=millis();++refillCount;}
      if(replyEnded){
        if(!statsPrinted){refillWaitMs+=millis()-refillAt;statsPrinted=true;Serial.printf("Lumo Live: playback buffer waits %u, total %lu ms (includes final quiet tail).\n",refillCount,(unsigned long)refillWaitMs);}
        return -2;
      }
      return 0;
    }
    // A real underflow recovers as one bounded refill instead of repeatedly
    // resuming on tiny fragments. Always drain the final short tail.
    if(refilling&&!replyEnded&&available<4096&&millis()-refillAt<180)return 0;
    if(refilling){refillWaitMs+=millis()-refillAt;refilling=false;}
    const size_t got=fifo->pop(pcm,min(n,available));credit.fetch_add(got);return int(got);
  }
};
