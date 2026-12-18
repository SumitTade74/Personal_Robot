// Screen + touch test for the Waveshare 3.2" TFT Touch Shield on the Arduino UNO Q.
// Shows colour fills, then two Mickey eyes; touching the screen draws dots and
// prints the raw touch position. Set the shield's SPI switch to D11/D12/D13.
//
// Shield pins (Waveshare manual): LCD CS D10, DC D7, RST D8, backlight D9,
// touch CS D4, touch IRQ D3, SD CS D5, SPI D11/D12/D13.

#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <XPT2046_Touchscreen.h>

const int LCD_CS = 10, LCD_DC = 7, LCD_RST = 8, LCD_BL = 9;
const int TP_CS = 4, TP_IRQ = 3, SD_CS = 5;

Adafruit_ILI9341 tft(LCD_CS, LCD_DC, LCD_RST);
XPT2046_Touchscreen touch(TP_CS, TP_IRQ);

const uint16_t EYE = 0xF7BE;  // #f2f5f7 in RGB565

void drawEyes() {
  tft.fillScreen(ILI9341_BLACK);
  tft.fillRoundRect(160 - 35 - 70, 60, 70, 80, 22, EYE);
  tft.fillRoundRect(160 + 35, 60, 70, 80, 22, EYE);
  tft.setTextColor(0x7C33);  // grey like the name text
  tft.setTextSize(1);
  tft.setCursor(142, 222);
  tft.print("MICKEY");
  tft.setTextColor(ILI9341_WHITE);
  tft.setCursor(8, 8);
  tft.print("touch me");
}

void setup() {
  pinMode(SD_CS, OUTPUT); digitalWrite(SD_CS, HIGH);   // keep the SD card quiet on the bus
  pinMode(TP_CS, OUTPUT); digitalWrite(TP_CS, HIGH);
  pinMode(LCD_BL, OUTPUT); digitalWrite(LCD_BL, HIGH); // backlight on

  tft.begin();
  tft.setRotation(1);  // landscape 320x240
  touch.begin();
  touch.setRotation(1);

  const uint16_t colours[] = {ILI9341_RED, ILI9341_GREEN, ILI9341_BLUE, ILI9341_WHITE};
  for (uint16_t c : colours) { tft.fillScreen(c); delay(400); }

  unsigned long t = millis();
  tft.fillScreen(ILI9341_BLACK);
  unsigned long ms = millis() - t;
  drawEyes();
  tft.setCursor(8, 20);
  tft.print("full redraw: "); tft.print(ms); tft.print(" ms");
}

void loop() {
  if (touch.touched()) {
    TS_Point p = touch.getPoint();  // raw 0..4095, calibrated later
    int x = map(p.x, 200, 3900, 0, 320), y = map(p.y, 200, 3900, 0, 240);
    tft.fillCircle(constrain(x, 0, 319), constrain(y, 0, 239), 4, 0xFB54);  // pink dot
    tft.fillRect(200, 8, 120, 10, ILI9341_BLACK);
    tft.setCursor(200, 8);
    tft.print(p.x); tft.print(","); tft.print(p.y);
    delay(15);
  }
}
