#pragma once
#include <Wire.h>
#include <SPI.h>
#include <PixyToy_ST7789_18bit.h>
#include "AiConfig.h"
#include "FaceExpression.h"

// MCP23017 at 0x27: LCD CS0/2/3/6/10/12, backlights1/5/7/8/9/11,
// power hold4, LIS3DH CS14. Main task owns all display/tap SPI transactions.
class AiBoard {
  static constexpr uint16_t displayCs=(1<<0)|(1<<2)|(1<<3)|(1<<6)|(1<<10)|(1<<12);
  uint16_t outputs=displayCs|(1<<14)|(1<<4)|(1<<1)|(1<<5)|(1<<7)|(1<<8)|(1<<9)|(1<<11);
  Arduino_ESP32SPI bus{27,5,18,23,19,VSPI,true};
  PixyToy_ST7789_18bit gfx{&bus,33,0,true,240,240,0,0,0,0};
  bool tapAvailable=false;uint32_t lastTap=0,lastFrame=0;String lastStatus;
  FaceExpressionState expression;
  void reg(uint8_t address,uint8_t value){Wire1.beginTransmission(0x27);Wire1.write(address);Wire1.write(value);Wire1.endTransmission();}
  void flush(){reg(0x14,outputs&255);reg(0x15,outputs>>8);}
  void displays(bool on){outputs|=(1<<14);if(on)outputs&=~displayCs;else outputs|=displayCs;flush();}
  uint8_t gyro(uint8_t address,uint8_t value=0,bool write=false){
    displays(false);SPI.beginTransaction(SPISettings(400000,MSBFIRST,SPI_MODE3));
    outputs&=~(1<<14);flush();SPI.transfer(write?address:address|0x80);
    const uint8_t result=SPI.transfer(value);outputs|=1<<14;flush();SPI.endTransaction();return result;
  }
public:
  bool setExpression(FaceExpression value,uint32_t duration){return expression.set(value,duration,millis());}
  void resetExpression(){expression.reset();}
  void begin(){
    Wire1.begin(16,4);Wire1.setClock(400000);
    // Program output latches before enabling outputs; leave other peripherals off.
    flush();reg(0,0);reg(1,0);SPI.begin(18,19,23,5);pinMode(5,OUTPUT);digitalWrite(5,HIGH);
    displays(true);gfx.begin(40000000);gfx.fillScreen(BLACK);displays(false);
    tapAvailable=gyro(0x0f)==0x33;
    if(tapAvailable){
      gyro(0x20,0x57,true);gyro(0x23,0x08,true);gyro(0x24,0x08,true);
      gyro(0x38,0x15,true);gyro(0x3a,AI_TAP_THRESHOLD,true);
      gyro(0x3b,10,true);gyro(0x3c,20,true);gyro(0x3d,255,true);gyro(0x39);
    }
    Serial.println(tapAvailable?"AI: cube tap sensor ready.":"AI: tap sensor unavailable; press Enter in serial monitor.");
  }
  bool tapped(){
    if(!tapAvailable)return false;
    const bool click=(gyro(0x39)&0x50)==0x50;
    if(!click||millis()-lastTap<500)return false;lastTap=millis();return true;
  }
  void draw(const char* status,float amplitude,bool talking,void (*serviceAudio)()){
    const uint32_t now=millis();if(now-lastFrame<100)return;lastFrame=now;
    const bool changed=lastStatus!=status;lastStatus=status;
    displays(true);
    if(changed){gfx.fillRect(0,6,240,52,BLACK);gfx.setTextSize(strlen(AI_ASSISTANT_NAME)>18?1:2);gfx.setTextColor(WHITE);gfx.setCursor(12,8);gfx.print(AI_ASSISTANT_NAME);gfx.setTextSize(1);gfx.setCursor(12,38);gfx.setTextColor(0x07ff);gfx.print(status);}
    const auto acting=expression.current(now);
    const bool laughing=acting==FaceExpression::Laugh,wondering=acting==FaceExpression::Wonder,crying=acting==FaceExpression::Cry,dizzy=acting==FaceExpression::Dizzy;
    const float t=now*.001f;const unsigned blink=now%4300;
    const float open=blink<160?.06f+.94f*fabsf(float(blink)-80)/80:1;
    const int gaze=int(sinf(t*(dizzy?3.0f:.71f))*(dizzy?12:7)),bob=int(sinf(t*(laughing?8.0f:1.8f))*(laughing?5:2));
    gfx.fillRect(110,58,20,40,BLACK);
    if(wondering){gfx.setTextSize(2);gfx.setTextColor(0xffe0);gfx.setCursor(114,62);gfx.print('?');}
    for(int eye=0;eye<2;eye++){
      gfx.fillRect(eye?128:38,58,76,110,BLACK);
      const int height=max(3,int((eye?60:68)*open));
      const int center=(eye?165:75)+gaze;
      if(dizzy){
        int px=center,py=110+bob;
        for(int point=1;point<=44;point++){
          const float angle=point*.48f+t*3,rad=point*.42f;
          const int x=center+int(cosf(angle)*rad),y=110+bob+int(sinf(angle)*rad);
          gfx.drawLine(px,py,x,y,0xbfff);px=x;py=y;
        }
      }else if(laughing){
        gfx.drawLine(center-22,116+bob,center-10,105+bob,0xbfff);
        gfx.drawLine(center-10,105+bob,center+10,105+bob,0xbfff);
        gfx.drawLine(center+10,105+bob,center+22,116+bob,0xbfff);
      }else{
        const int eyeHeight=wondering&&eye==1?max(3,height*2/3):height;
        gfx.fillRoundRect(center-25,110+bob-eyeHeight/2,50,eyeHeight,min(24,eyeHeight/2),0xbfff);
        if(eyeHeight>18)gfx.fillCircle(center+(wondering?-3:0),110+bob+(crying?6:wondering?-7:0),9,BLACK);
        if(wondering)gfx.drawLine(center-22,eye?72:62,center+22,eye?68:62,0xffe0);
        if(crying){
          gfx.drawLine(center-22,eye?69:80,center+22,eye?80:69,0xbfff);
          const int dropY=135+(now/35+eye*9)%20;
          gfx.fillTriangle(center-15,dropY-8,center-19,dropY,center-11,dropY,0x05ff);
          gfx.fillCircle(center-15,dropY+1,4,0x05ff);
        }
      }
      // Audio refills are CPU-only. Deselect panels before returning to SPI.
      displays(false);serviceAudio();displays(true);
    }
    gfx.fillRect(86,168,68,36,BLACK);
    if(dizzy){for(int x=95;x<145;x++)gfx.drawPixel(x,179+int(sinf(x*.28f+t*7)*4),0xbfff);}
    else if(laughing){gfx.fillRoundRect(101,170,38,20+int(amplitude*8),8,0xbfff);gfx.fillRoundRect(105,174,30,12+int(amplitude*8),5,BLACK);}
    else if(wondering){gfx.drawRoundRect(111,170,18,22+int(amplitude*5),8,0xbfff);}
    else if(crying&&!talking){gfx.drawLine(96,187,108,178,0xbfff);gfx.drawLine(108,178,132,178,0xbfff);gfx.drawLine(132,178,144,187,0xbfff);}
    else if(talking)gfx.drawRoundRect(104,170-int(amplitude*2),32,6+int(amplitude*16),4,0xbfff);
    else{gfx.drawLine(96,174,108,180,0xbfff);gfx.drawLine(108,180,132,180,0xbfff);gfx.drawLine(132,180,144,174,0xbfff);}
    displays(false);
  }
};
