#pragma once
// ST7789 panel (LovyanGFX), LVGL setup, and CST816T touch.
#include <Arduino.h>

void     displayBegin();                 // panel, LVGL, touch input. Backlight stays off.
void     displaySetBacklight(uint8_t percent);
void     displaySleep();                 // backlight off + panel sleep (keeps the image)
void     displayWake();
uint32_t displayLastTouchMs();           // millis() of the last touch, 0 if none
void     displayIgnoreTouchUntilRelease(); // the touch that woke the screen shouldn't press anything
// Drawing cost since the last reset (serial "ui"): frames that sent pixels, pixels sent, and the
// microseconds those refresh cycles took (render + SPI).
void     displayStats(uint32_t &frames, uint64_t &px, uint32_t &us);
void     displayStatsReset();
