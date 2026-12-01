#ifndef PIXYTOY_ST7789_18BIT_H
#define PIXYTOY_ST7789_18BIT_H

#include <Arduino_GFX_Library.h>
#include <Arduino_TFT_18bit.h>

class PixyToy_ST7789_18bit : public Arduino_TFT_18bit
{
public:
  PixyToy_ST7789_18bit(
      Arduino_DataBus *bus, int8_t rst = GFX_NOT_DEFINED, uint8_t rotation = 0,
      bool ips = false, int16_t width = 240, int16_t height = 320,
      uint8_t colOffset1 = 0, uint8_t rowOffset1 = 0,
      uint8_t colOffset2 = 0, uint8_t rowOffset2 = 0);

  void begin(int32_t speed = GFX_NOT_DEFINED) override;
  void setRotation(uint8_t rotation) override;
  void writeAddrWindow(int16_t x, int16_t y, uint16_t width, uint16_t height) override;
  void invertDisplay(bool invert) override;
  void displayOn() override;
  void displayOff() override;
  size_t write(uint8_t character) override;
  void setSmoothTextBackground(uint16_t color) { smoothBackground = color; }
  // The same driver serves six independent controllers. Cached address-window
  // coordinates belong to the previously selected controller, not the next one.
  void invalidateAddressWindow() { _currentX = _currentY = -1; _currentW = _currentH = 0; }

  // JPEGDEC's RGB8888 output is stored as R, G, B, A bytes. The ST7789
  // consumes the upper six bits of each R/G/B byte in RGB666 mode.
  void drawRGB8888Bitmap(int16_t x, int16_t y, const uint32_t *bitmap,
                         int16_t width, int16_t height);
  // Packed R, G, B bytes. In RGB666 mode the ST7789 ignores each byte's
  // lowest two bits, so a lossless RGB888 SD asset can be sent directly.
  void drawRGB888Bitmap(int16_t x, int16_t y, const uint8_t *bitmap,
                        int16_t width, int16_t height);
  void fillRGB888Rect(int16_t x, int16_t y, int16_t width, int16_t height,
                      uint8_t red, uint8_t green, uint8_t blue);

protected:
  uint16_t smoothBackground = 0;
  void tftInit() override;
};

#endif
