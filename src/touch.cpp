// Minimal driver for the T-Display-S3 touch panel.
// Current boards ship a CST816 (I2C 0x15); early boards used a CST328 (0x1A).
// Protocols follow LilyGO's TouchLib (ModulesCSTSelf / ModulesCSTMutual) and
// the report validation follows LilyGO's SensorLib (TouchClassCST816).
#include <Wire.h>
#include <driver/gpio.h>
#include "app.h"

static uint8_t tAddr = 0;
static uint8_t chipId = 0, chipFw = 0;

uint8_t touchAddr() { return tAddr; }

String touchInfo() {
  if (tAddr == 0x1A) return "CST328";
  if (tAddr != 0x15) return "none";
  // Chip ID register values per the CST816 family datasheets.
  const char* name = chipId == 0xB4 ? "CST816S" : chipId == 0xB5 ? "CST816T" : chipId == 0xB6 ? "CST816D" : "CST816";
  char b[24];
  snprintf(b, sizeof b, "%s fw %u", name, chipFw);
  return String(b);
}

static bool probe(uint8_t a) {
  Wire.beginTransmission(a);
  return Wire.endTransmission() == 0;
}

static uint8_t readReg(uint8_t addr, uint8_t reg) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return 0;
  if (Wire.requestFrom((int)addr, 1) != 1) return 0;
  return Wire.read();
}

bool touchBegin() {
  gpio_hold_dis((gpio_num_t)PIN_TOUCH_RES);  // held high through deep sleep, see touchSleep()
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
    chipId = readReg(0x15, 0xA7);
    chipFw = readReg(0x15, 0xA9);
    // DisAutoSleep (0xFE) = 1 so the chip keeps answering I2C polls.
    Wire.beginTransmission(0x15);
    Wire.write(0xFE);
    Wire.write(0x01);
    Wire.endTransmission();
  }
  return tAddr != 0;
}

TouchKind touchRead(int16_t& x, int16_t& y) {
  if (tAddr == 0x15) {
    uint8_t d[7];
    Wire.beginTransmission(0x15);
    Wire.write(0x00);
    if (Wire.endTransmission(false) != 0) return TOUCH_NONE;
    if (Wire.requestFrom((int)0x15, 7) != 7) return TOUCH_NONE;
    for (int i = 0; i < 7; i++) d[i] = Wire.read();
    x = ((d[3] & 0x0F) << 8) | d[4];
    y = ((d[5] & 0x0F) << 8) | d[6];
    return touchClassify(d[2], x, y);
  }
  if (tAddr == 0x1A) {
    uint8_t d[7];
    Wire.beginTransmission(0x1A);
    Wire.write(0xD0);
    Wire.write(0x00);
    if (Wire.endTransmission(false) != 0) return TOUCH_NONE;
    if (Wire.requestFrom((int)0x1A, 7) != 7) return TOUCH_NONE;
    for (int i = 0; i < 7; i++) d[i] = Wire.read();
    Wire.beginTransmission(0x1A);  // sync byte, as TouchLib does
    Wire.write(0xD0);
    Wire.write(0x00);
    Wire.write(0xAB);
    Wire.endTransmission();
    x = (d[1] << 4) | (d[3] >> 4);
    y = (d[2] << 4) | (d[3] & 0x0F);
    return touchClassify(d[5], x, y);
  }
  return TOUCH_NONE;
}

void touchSleep() {
  if (tAddr == 0x15) {
    Wire.beginTransmission(0x15);
    Wire.write(0xE5);
    Wire.write(0x03);
    Wire.endTransmission();
  }
  // Keep the reset line high through deep sleep (as LilyGO's sleep example
  // does). Left floating, its level during sleep is undefined.
  digitalWrite(PIN_TOUCH_RES, HIGH);
  gpio_hold_en((gpio_num_t)PIN_TOUCH_RES);
}
