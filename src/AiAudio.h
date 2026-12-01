#pragma once
#include <Arduino.h>
#include <driver/i2s.h>
#include <atomic>
#include "AiConfig.h"

// Original cube: SPH0645 RX and speaker TX share BCLK26/WS15 on I2S0.
// Only one direction is installed at a time. No SD recordings or decoder tasks.
class AiMicrophone {
  std::atomic<bool> running{false},workerActive{false},stopRequested{false};
  std::atomic<int> result{0};
  std::atomic<unsigned> samples{0};
  bool installed=false;
  bool (*sink)(const uint8_t*,size_t)=nullptr;
  bool (*gate)()=nullptr;
  TaskHandle_t task=nullptr;
  static void worker(void* arg){
    auto& self=*static_cast<AiMicrophone*>(arg);
    ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
    float dc[2]={},floor=120;uint64_t energy[2]={};int slot=-1;
    unsigned voiced=0,quiet=0,bytes=0;bool speech=false;
    uint32_t started=millis(),speechAt=0,progress=started;
    while(!self.stopRequested){
      int32_t raw[256];int16_t pcm[128];size_t got=0;
      auto error=i2s_read(I2S_NUM_0,raw,sizeof(raw),&got,pdMS_TO_TICKS(10));
      if(error!=ESP_OK&&error!=ESP_ERR_TIMEOUT){self.result=-1;break;}
      if(got%8){self.result=-1;break;}
      if(got){
        progress=millis();unsigned count=0;
        for(size_t i=0;i<got/8;i++){
          int32_t centered[2];
          for(int c=0;c<2;c++){float v=raw[i*2+c]>>14;dc[c]+=(v-dc[c])*.005f;centered[c]=int32_t(v-dc[c]);}
          if(self.samples<8000){++self.samples;for(int c=0;c<2;c++)energy[c]+=abs(centered[c]);continue;}
          if(slot<0)slot=energy[1]>energy[0]?1:0;
          pcm[count++]=int16_t(constrain(centered[slot],-32768,32767));
        }
        if(!self.gate()){started=millis();continue;}
        if(count){
          if(!self.sink(reinterpret_cast<uint8_t*>(pcm),count*2)){self.result=-1;break;}
          bytes+=count*2;uint32_t total=0;for(unsigned i=0;i<count;i++)total+=abs(int32_t(pcm[i]));
          const float mean=float(total)/count;
          if(mean>max(300.0f,floor*3.0f)){
            voiced+=count;quiet=0;
            if(!speech&&voiced>=2400){speech=true;speechAt=millis();Serial.println("AI mic: speech detected.");}
          }else if(!speech){floor=floor*.98f+mean*.02f;voiced=0;}
          else quiet+=count;
          if(speech&&quiet>=16*AI_END_SILENCE_MS&&bytes>=16000){Serial.println("AI mic: silence cutoff; commit.");self.result=1;break;}
        }
      }
      if(!speech&&millis()-started>=AI_NO_SPEECH_MS){self.result=2;break;}
      if(speech&&millis()-speechAt>=AI_MAX_UTTERANCE_MS){self.result=1;break;}
      if(bytes>=768000){self.result=1;break;}
      if(millis()-progress>1000){self.result=-1;break;}
      vTaskDelay(1);
    }
    self.running=false;self.workerActive=false;vTaskDelete(nullptr);
  }
public:
  bool busy()const{return running;}
  bool ready()const{return running&&samples>=8000&&gate&&gate();}
  int takeResult(){return result.exchange(0);}
  void stop(){
    stopRequested=true;
    if(workerActive){xTaskNotifyGive(task);while(workerActive)delay(1);}
    if(installed)i2s_driver_uninstall(I2S_NUM_0);
    installed=false;running=false;
  }
  bool start(bool (*writer)(const uint8_t*,size_t),bool (*captureGate)()){
    if(running||workerActive)return false;
    sink=writer;gate=captureGate;result=0;samples=0;stopRequested=false;workerActive=true;
    if(xTaskCreatePinnedToCore(worker,"ai-microphone",6144,this,2,&task,1)!=pdPASS){workerActive=false;return false;}
    i2s_config_t cfg={};cfg.mode=i2s_mode_t(I2S_MODE_MASTER|I2S_MODE_RX);cfg.sample_rate=16000;
    cfg.bits_per_sample=I2S_BITS_PER_SAMPLE_32BIT;cfg.bits_per_chan=I2S_BITS_PER_CHAN_32BIT;
    cfg.channel_format=I2S_CHANNEL_FMT_RIGHT_LEFT;cfg.communication_format=I2S_COMM_FORMAT_STAND_I2S;
    cfg.intr_alloc_flags=ESP_INTR_FLAG_LEVEL1;cfg.dma_buf_count=4;cfg.dma_buf_len=128;
    i2s_pin_config_t pins={};pins.mck_io_num=-1;pins.bck_io_num=26;pins.ws_io_num=15;pins.data_out_num=-1;pins.data_in_num=34;
    pinMode(25,OUTPUT);digitalWrite(25,LOW);
    installed=i2s_driver_install(I2S_NUM_0,&cfg,0,nullptr)==ESP_OK;
    if(!installed||i2s_set_pin(I2S_NUM_0,&pins)!=ESP_OK){stop();return false;}
    running=true;xTaskNotifyGive(task);return true;
  }
};

class AiSpeaker {
  bool running=false,draining=false,completed=false;uint32_t lastProgress=0,drainAt=0,waitingAt=0;
  int16_t output[256];size_t pending=0,offset=0;float level=0;
  int (*reader)(uint8_t*,size_t)=nullptr;
public:
  bool busy()const{return running;}
  bool successful()const{return completed;}
  float amplitude()const{return level;}
  void stop(){if(running){i2s_zero_dma_buffer(I2S_NUM_0);i2s_driver_uninstall(I2S_NUM_0);}running=false;level=0;completed=false;}
  bool start(int (*source)(uint8_t*,size_t)){
    if(running)return false;
    i2s_config_t cfg={};cfg.mode=i2s_mode_t(I2S_MODE_MASTER|I2S_MODE_TX);cfg.sample_rate=16000;
    cfg.bits_per_sample=I2S_BITS_PER_SAMPLE_16BIT;cfg.channel_format=I2S_CHANNEL_FMT_RIGHT_LEFT;
    cfg.communication_format=I2S_COMM_FORMAT_STAND_I2S;cfg.intr_alloc_flags=ESP_INTR_FLAG_LEVEL1;
    cfg.dma_buf_count=8;cfg.dma_buf_len=160;cfg.tx_desc_auto_clear=true;
    i2s_pin_config_t pins={};pins.mck_io_num=-1;pins.bck_io_num=26;pins.ws_io_num=15;pins.data_out_num=25;pins.data_in_num=-1;
    if(i2s_driver_install(I2S_NUM_0,&cfg,0,nullptr)!=ESP_OK)return false;
    if(i2s_set_pin(I2S_NUM_0,&pins)!=ESP_OK){i2s_driver_uninstall(I2S_NUM_0);return false;}
    i2s_zero_dma_buffer(I2S_NUM_0);running=true;draining=completed=false;reader=source;
    pending=offset=0;lastProgress=millis();waitingAt=0;return true;
  }
  void update(){
    if(!running)return;
    if(draining){if(millis()-drainAt>=90){stop();completed=true;}return;}
    for(int chunk=0;chunk<12;chunk++){
      if(pending==offset){
        uint8_t pcm[256];const int got=reader(pcm,sizeof(pcm));
        if(got==-2){draining=true;drainAt=millis();return;}
        if(got<0){stop();return;}
        if(!got){if(!waitingAt)waitingAt=millis();if(millis()-waitingAt>15000)stop();return;}
        waitingAt=0;lastProgress=millis();uint32_t total=0;
        for(int i=0;i<got/2;i++){
          const int16_t sample=int16_t(pcm[i*2]|uint16_t(pcm[i*2+1])<<8);
          total+=abs(int32_t(sample));output[i*2]=output[i*2+1]=int32_t(sample)*AI_VOLUME_PERCENT/100;
        }
        level=.35f*level+.65f*min(1.0f,float(total)/(got/2)/4500.0f);pending=got*2;offset=0;
      }
      size_t written=0;const auto error=i2s_write(I2S_NUM_0,reinterpret_cast<uint8_t*>(output)+offset,pending-offset,&written,0);
      offset+=written;if(written)lastProgress=millis();
      if((error!=ESP_OK&&error!=ESP_ERR_TIMEOUT)||millis()-lastProgress>500){stop();return;}
      if(!written)return;
    }
  }
};
