#include "PixyToy_ST7789_18bit.h"

#include <SPI.h>
#include "SmoothFontData.h"

size_t PixyToy_ST7789_18bit::write(uint8_t c)
{
  if (gfxFont || textsize_x != textsize_y || textsize_x < 1 || textsize_x > 5 ||
      (c != '\n' && c != '\r' && (c < 32 || c > 126))) {
    return Arduino_GFX::write(c);
  }
  const uint8_t size = textsize_x;
  const int16_t w = 6 * size, h = 8 * size;
  if (c == '\r') return 1;
  if (c == '\n') { cursor_x = 0; cursor_y += h; return 1; }
  if (wrap && cursor_x + w > width()) { cursor_x = 0; cursor_y += h; }
  const uint8_t* fonts[] = {smoothFont1, smoothFont2, smoothFont3, smoothFont4, smoothFont5};
  const uint8_t* glyph = fonts[size - 1] + (c - 32) * (w * h / 2);
  const uint16_t bg = textbgcolor != textcolor ? textbgcolor : smoothBackground;
  const uint8_t fgRgb[] = {uint8_t(((textcolor >> 11) & 31) * 255 / 31),
                          uint8_t(((textcolor >> 5) & 63) * 255 / 63),
                          uint8_t((textcolor & 31) * 255 / 31)};
  const uint8_t bgRgb[] = {uint8_t(((bg >> 11) & 31) * 255 / 31),
                          uint8_t(((bg >> 5) & 63) * 255 / 63),
                          uint8_t((bg & 31) * 255 / 31)};
  uint8_t row[30 * 3];
  for (int16_t y = 0; y < h; ++y) {
    int16_t first = w, last = -1;
    for (int16_t x = 0; x < w; ++x) {
      int offset = y * w + x;
      uint8_t packed = pgm_read_byte(glyph + offset / 2);
      uint8_t alpha = offset & 1 ? packed & 15 : packed >> 4;
      if (alpha || textbgcolor != textcolor) { first = min(first, x); last = x; }
      for (uint8_t channel = 0; channel < 3; ++channel) {
        row[x * 3 + channel] = (fgRgb[channel] * alpha + bgRgb[channel] * (15-alpha) + 7) / 15;
      }
    }
    first = max(first, int16_t(-cursor_x));
    last = min(last, int16_t(width() - cursor_x - 1));
    if (last >= first && cursor_y + y >= 0 && cursor_y + y < height())
      drawRGB888Bitmap(cursor_x + first, cursor_y + y,
                                        row + first * 3, last - first + 1, 1);
  }
  cursor_x += w;
  return 1;
}

namespace
{
constexpr uint8_t MADCTL_MY = 0x80;
constexpr uint8_t MADCTL_MX = 0x40;
constexpr uint8_t MADCTL_MV = 0x20;
constexpr uint8_t MADCTL_RGB = 0x00;
constexpr uint16_t RESET_DELAY_MS = 120;
} // namespace

PixyToy_ST7789_18bit::PixyToy_ST7789_18bit(
    Arduino_DataBus *bus, int8_t rst, uint8_t rotation,
    bool ips, int16_t width, int16_t height,
    uint8_t colOffset1, uint8_t rowOffset1,
    uint8_t colOffset2, uint8_t rowOffset2)
    : Arduino_TFT_18bit(bus, rst, rotation, ips, width, height,
                        colOffset1, rowOffset1, colOffset2, rowOffset2)
{
}

void PixyToy_ST7789_18bit::begin(int32_t speed)
{
#if defined(ESP32) || defined(ARDUINO_ARCH_NRF52840)
  _override_datamode = SPI_MODE3;
#endif
  Arduino_TFT::begin(speed);
}

void PixyToy_ST7789_18bit::setRotation(uint8_t rotation)
{
  Arduino_TFT::setRotation(rotation);
  uint8_t madctl;
  switch (_rotation)
  {
  case 1:
    madctl = MADCTL_MX | MADCTL_MV | MADCTL_RGB;
    break;
  case 2:
    madctl = MADCTL_MX | MADCTL_MY | MADCTL_RGB;
    break;
  case 3:
    madctl = MADCTL_MY | MADCTL_MV | MADCTL_RGB;
    break;
  default:
    madctl = MADCTL_RGB;
    break;
  }

  _bus->beginWrite();
  _bus->writeCommand(ST7789_MADCTL);
  _bus->write(madctl);
  _bus->endWrite();
}

void PixyToy_ST7789_18bit::writeAddrWindow(
    int16_t x, int16_t y, uint16_t width, uint16_t height)
{
  if ((x != _currentX) || (width != _currentW))
  {
    _currentX = x;
    _currentW = width;
    x += _xStart;
    _bus->writeC8D16D16(ST7789_CASET, x, x + width - 1);
  }

  if ((y != _currentY) || (height != _currentH))
  {
    _currentY = y;
    _currentH = height;
    y += _yStart;
    _bus->writeC8D16D16(ST7789_RASET, y, y + height - 1);
  }

  _bus->writeCommand(ST7789_RAMWR);
}

void PixyToy_ST7789_18bit::invertDisplay(bool invert)
{
  _bus->sendCommand(_ips ? (invert ? ST7789_INVOFF : ST7789_INVON)
                         : (invert ? ST7789_INVON : ST7789_INVOFF));
}

void PixyToy_ST7789_18bit::displayOn()
{
  _bus->sendCommand(ST7789_SLPOUT);
  delay(RESET_DELAY_MS);
}

void PixyToy_ST7789_18bit::displayOff()
{
  _bus->sendCommand(ST7789_SLPIN);
  delay(RESET_DELAY_MS);
}

void PixyToy_ST7789_18bit::drawRGB8888Bitmap(
    int16_t x, int16_t y, const uint32_t *bitmap,
    int16_t width, int16_t height)
{
  if (!bitmap || width <= 0 || height <= 0 || x < 0 || y < 0 ||
      x + width > this->width() || y + height > this->height())
  {
    return;
  }

  startWrite();
  writeAddrWindow(x, y, width, height);
  const uint8_t *rgba = reinterpret_cast<const uint8_t *>(bitmap);
  uint32_t pixelCount = static_cast<uint32_t>(width) * height;
    // JPEG decoder output is RGB8888, while the panel needs three RGB666
    // bytes per pixel. Batch SPI transfers instead of 172,800 byte writes
    // per 240x240 frame. Small stack scratch keeps heap use unchanged.
    alignas(4) uint8_t packed[64 * 3];
    while (pixelCount) {
      const uint32_t count = pixelCount < 64 ? pixelCount : 64;
      for (uint32_t i=0;i<count;++i,rgba+=4) {
        packed[i*3]=rgba[0]&0xFC;
        packed[i*3+1]=rgba[1]&0xFC;
        packed[i*3+2]=rgba[2]&0xFC;
      }
      _bus->writeBytes(packed,count*3);
      pixelCount-=count;
    }
  endWrite();
}

void PixyToy_ST7789_18bit::drawRGB888Bitmap(
    int16_t x, int16_t y, const uint8_t *bitmap,
    int16_t width, int16_t height)
{
  if (!bitmap || width <= 0 || height <= 0 || x < 0 || y < 0 ||
      x + width > this->width() || y + height > this->height())
  {
    return;
  }

  startWrite();
  writeAddrWindow(x, y, width, height);
  _bus->writeBytes(const_cast<uint8_t *>(bitmap),
                   static_cast<uint32_t>(width) * height * 3U);
  endWrite();
}

void PixyToy_ST7789_18bit::fillRGB888Rect(
    int16_t x, int16_t y, int16_t width, int16_t height,
    uint8_t red, uint8_t green, uint8_t blue)
{
  if (width <= 0 || height <= 0 || x < 0 || y < 0 ||
      x + width > this->width() || y + height > this->height())
  {
    return;
  }

  startWrite();
  writeAddrWindow(x, y, width, height);
  uint32_t pixelCount = static_cast<uint32_t>(width) * height;
  while (pixelCount--)
  {
    _bus->write(red & 0xFC);
    _bus->write(green & 0xFC);
    _bus->write(blue & 0xFC);
  }
  endWrite();
}

void PixyToy_ST7789_18bit::tftInit()
{
  if (_rst != GFX_NOT_DEFINED)
  {
    pinMode(_rst, OUTPUT);
    digitalWrite(_rst, HIGH);
    delay(100);
    digitalWrite(_rst, LOW);
    delay(RESET_DELAY_MS);
    digitalWrite(_rst, HIGH);
    delay(RESET_DELAY_MS);
  }

  _bus->sendCommand(ST7789_SWRESET);
  delay(RESET_DELAY_MS);

  uint8_t initOperations[] = {
      BEGIN_WRITE,
      WRITE_COMMAND_8, ST7789_SLPOUT,
      END_WRITE,
      DELAY, RESET_DELAY_MS,
      BEGIN_WRITE,
      WRITE_C8_D8, ST7789_COLMOD, 0x66, // RGB666: 18-bit color
      WRITE_C8_D8, ST7789_MADCTL, 0x00,
      WRITE_COMMAND_8, 0xB2,
      WRITE_BYTES, 5, 0x0C, 0x0C, 0x00, 0x33, 0x33,
      WRITE_C8_D8, 0xB7, 0x35,
      WRITE_C8_D8, 0xBB, 0x19,
      WRITE_C8_D8, 0xC0, 0x2C,
      WRITE_C8_D8, 0xC2, 0x01,
      WRITE_C8_D8, 0xC3, 0x12,
      WRITE_C8_D8, 0xC4, 0x20,
      WRITE_C8_D8, 0xC6, 0x0F,
      WRITE_C8_D16, 0xD0, 0xA4, 0xA1,
      WRITE_COMMAND_8, 0xE0,
      WRITE_BYTES, 14,
      0xF0, 0x09, 0x13, 0x12, 0x12, 0x2B, 0x3C,
      0x44, 0x4B, 0x1B, 0x18, 0x17, 0x1D, 0x21,
      WRITE_COMMAND_8, 0xE1,
      WRITE_BYTES, 14,
      0xF0, 0x09, 0x13, 0x0C, 0x0D, 0x27, 0x3B,
      0x44, 0x4D, 0x0B, 0x17, 0x17, 0x1D, 0x21,
      WRITE_COMMAND_8, ST7789_NORON,
      END_WRITE,
      DELAY, 10,
      BEGIN_WRITE,
      WRITE_COMMAND_8, ST7789_DISPON,
      END_WRITE};

  _bus->batchOperation(initOperations, sizeof(initOperations));
  if (_ips)
  {
    _bus->sendCommand(ST7789_INVON);
  }
}
