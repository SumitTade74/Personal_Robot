// Touch probe 7: is D12 (PB14) actually set up as SPI MISO?
// Reads the STM32U585 GPIOB mode/alternate-function registers after the LCD has
// started. SPI2 on PB13/PB14/PB15 needs mode 2 (alternate) and AF5.
// Then forces PB14 to AF5 and checks if hardware SPI reads the touch chip right
// (untouched: y ~ 4095, z1 ~ 0, z2 ~ 4090).

#include <Arduino_RouterBridge.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>

const int LCD_CS = 10, LCD_DC = 7, LCD_RST = 8, LCD_BL = 9;
const int TP_CS = 4, TP_IRQ = 3, SD_CS = 5;
Adafruit_ILI9341 tft(LCD_CS, LCD_DC, LCD_RST);

volatile uint32_t *const GPIOB_MODER = (uint32_t *)0x42020400;  // non-secure GPIOB
volatile uint32_t *const GPIOB_AFRH  = (uint32_t *)0x42020424;

int readHw(uint8_t cmd) {
  SPI.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
  digitalWrite(TP_CS, LOW);
  SPI.transfer(cmd);
  uint8_t hi = SPI.transfer(0), lo = SPI.transfer(0);
  digitalWrite(TP_CS, HIGH);
  SPI.endTransaction();
  return ((hi << 8) | lo) >> 3;
}

void pins(const char *when) {
  uint32_t m = *GPIOB_MODER, a = *GPIOB_AFRH;
  char line[128];
  snprintf(line, sizeof line, "%s: mode PB13=%lu PB14=%lu PB15=%lu  af PB13=%lu PB14=%lu PB15=%lu",
           when, (m >> 26) & 3, (m >> 28) & 3, (m >> 30) & 3, (a >> 20) & 15, (a >> 24) & 15, (a >> 28) & 15);
  Monitor.println(line);
}

void reading(const char *when) {
  readHw(0xB0);
  int y = readHw(0x90), z1 = readHw(0xB0), z2 = readHw(0xC0);
  char line[96];
  snprintf(line, sizeof line, "%s: y=%d z1=%d z2=%d", when, y, z1, z2);
  Monitor.println(line);
}

void setup() {
  Bridge.begin();
  Monitor.begin(115200);
  pinMode(SD_CS, OUTPUT); digitalWrite(SD_CS, HIGH);
  pinMode(TP_CS, OUTPUT); digitalWrite(TP_CS, HIGH);
  pinMode(LCD_BL, OUTPUT); digitalWrite(LCD_BL, HIGH);
  tft.begin(); tft.setRotation(1);
  tft.fillScreen(ILI9341_BLACK);
  tft.setTextSize(2); tft.setTextColor(ILI9341_YELLOW);
  tft.setCursor(10, 10); tft.print("touch probe 7");
}

void loop() {
  pins("before");
  reading("before");
  // force PB14 into alternate-function mode with AF5 (SPI2_MISO)
  *GPIOB_MODER = (*GPIOB_MODER & ~(3UL << 28)) | (2UL << 28);
  *GPIOB_AFRH  = (*GPIOB_AFRH & ~(15UL << 24)) | (5UL << 24);
  pins("forced");
  reading("forced");
  Monitor.println("----");
  delay(3000);
}
