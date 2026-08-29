#include "hardware/display.h"

LGFX tft;

void displayInit(uint8_t brightness) {
  tft.init();
  tft.setRotation(0);
  tft.setTextWrap(false);
  tft.setBrightness(brightness);
  tft.fillScreen(TFT_BLACK);
}

void displaySetBrightness(uint8_t brightness) {
  tft.setBrightness(brightness);
}
