// Host stand-in for the display: the "panel" is a 320x170 sprite that the
// simulator saves as a PNG.
#pragma once
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include "config.h"

class LGFX : public lgfx::LGFX_Sprite {
 public:
  void init() { setColorDepth(16); createSprite(SCREEN_W, SCREEN_H); }
  void setRotation(int) {}
  int brightness = 255;  // the simulator checks the backlight is off in sleep
  void setBrightness(int b) { brightness = b; }
  void sleep() {}
  void writeCommand(uint8_t) {}
  void writedata(uint8_t) {}
};
