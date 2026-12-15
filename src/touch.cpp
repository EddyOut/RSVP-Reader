// Minimal driver for the T-Display-S3 touch panel.
// Current boards ship a CST816 (I2C 0x15); early boards used a CST328 (0x1A).
// Protocols follow LilyGO's TouchLib (ModulesCSTSelf / ModulesCSTMutual).
#include <Wire.h>
#include "app.h"

static uint8_t tAddr = 0;

uint8_t touchAddr() { return tAddr; }

static bool probe(uint8_t a) {
  Wire.beginTransmission(a);
  return Wire.endTransmission() == 0;
}

bool touchBegin() {
  pinMode(PIN_TOUCH_RES, OUTPUT);
  digitalWrite(PIN_TOUCH_RES, LOW);
  delay(20);
  digitalWrite(PIN_TOUCH_RES, HIGH);
  delay(120);
  pinMode(PIN_TOUCH_INT, INPUT_PULLUP);
  Wire.begin(PIN_IIC_SDA, PIN_IIC_SCL, 400000);
  if (probe(0x15)) tAddr = 0x15;
  else if (probe(0x1A)) tAddr = 0x1A;
  if (tAddr == 0x15) {
    // DisAutoSleep (0xFE) = 1 so the chip keeps answering I2C polls.
    Wire.beginTransmission(0x15);
    Wire.write(0xFE);
    Wire.write(0x01);
    Wire.endTransmission();
  }
  return tAddr != 0;
}

bool touchRead(int16_t& x, int16_t& y) {
  if (tAddr == 0x15) {
    uint8_t d[7];
    Wire.beginTransmission(0x15);
    Wire.write(0x00);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((int)0x15, 7) != 7) return false;
    for (int i = 0; i < 7; i++) d[i] = Wire.read();
    if ((d[2] & 0x0F) == 0) return false;
    x = ((d[3] & 0x0F) << 8) | d[4];
    y = ((d[5] & 0x0F) << 8) | d[6];
    return true;
  }
  if (tAddr == 0x1A) {
    uint8_t d[7];
    Wire.beginTransmission(0x1A);
    Wire.write(0xD0);
    Wire.write(0x00);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((int)0x1A, 7) != 7) return false;
    for (int i = 0; i < 7; i++) d[i] = Wire.read();
    Wire.beginTransmission(0x1A);  // sync byte, as TouchLib does
    Wire.write(0xD0);
    Wire.write(0x00);
    Wire.write(0xAB);
    Wire.endTransmission();
    if ((d[5] & 0x0F) == 0) return false;
    x = (d[1] << 4) | (d[3] >> 4);
    y = (d[2] << 4) | (d[3] & 0x0F);
    return true;
  }
  return false;
}

void touchSleep() {
  if (tAddr == 0x15) {
    Wire.beginTransmission(0x15);
    Wire.write(0xE5);
    Wire.write(0x03);
    Wire.endTransmission();
  }
}
