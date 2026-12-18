// Benchmark 2: push pixels by writing the STM32U585 SPI2 registers directly,
// bypassing the slow Zephyr SPI driver (~3 Mbit/s whatever the clock).
// Prints the SPI2 setup the driver leaves behind, then times a direct push.

#include <Arduino_RouterBridge.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>

const int LCD_CS = 10, LCD_DC = 7, LCD_RST = 8, LCD_BL = 9, TP_CS = 4, SD_CS = 5;
Adafruit_ILI9341 tft(LCD_CS, LCD_DC, LCD_RST);

constexpr int W = 320, H = 240;
static uint16_t fb[W * H];

// STM32U5 SPI2 (non-secure, APB1)
struct SpiRegs { volatile uint32_t CR1, CR2, CFG1, CFG2, IER, SR, IFCR, AUTOCR, TXDR, r0[3], RXDR; };
static SpiRegs *const SPI2R = (SpiRegs *)0x40003800;
const uint32_t CR1_SPE = 1, CR1_CSTART = 1u << 9;
const uint32_t SR_TXP = 1u << 1, SR_TXC = 1u << 12, SR_EOT = 1u << 3;

void say(const char *s) { Monitor.println(s); }

void dumpRegs(const char *when) {
  char line[140];
  snprintf(line, sizeof line, "%s: CR1=%08lx CR2=%08lx CFG1=%08lx CFG2=%08lx SR=%08lx", when,
           (unsigned long)SPI2R->CR1, (unsigned long)SPI2R->CR2, (unsigned long)SPI2R->CFG1,
           (unsigned long)SPI2R->CFG2, (unsigned long)SPI2R->SR);
  say(line);
}

// Send n bytes (n multiple of 4) as fast as the FIFO takes them. CS/DC handled by caller.
bool directPush(const uint8_t *data, uint32_t n, uint32_t mbr) {
  uint32_t cr1 = SPI2R->CR1, cr2 = SPI2R->CR2, cfg1 = SPI2R->CFG1, cfg2 = SPI2R->CFG2;
  SPI2R->CR1 = cr1 & ~CR1_SPE;                                     // configure only while disabled
  SPI2R->CFG1 = (cfg1 & ~((7u << 28) | 0x1Fu | (0xFu << 5))) | (mbr << 28) | (3u << 5) | 7u;  // 8-bit frames, packets of 4 (TXP = room for 4)
  SPI2R->CFG2 = (cfg2 & ~(3u << 17)) | (1u << 17);                 // COMM = simplex transmitter
  SPI2R->CR2 = 0;                                                  // TSIZE 0: endless
  SPI2R->IFCR = 0xFFFFFFFF;
  SPI2R->CR1 = (cr1 & ~CR1_SPE) | CR1_SPE;
  SPI2R->CR1 |= CR1_CSTART;
  const uint32_t *w = (const uint32_t *)data;
  bool ok = true;
  for (uint32_t i = 0; i < n / 4; i++) {
    uint32_t guard = 100000;
    while (!(SPI2R->SR & SR_TXP)) if (!--guard) { ok = false; break; }
    if (!ok) break;
    SPI2R->TXDR = w[i];                                            // 32-bit write = 4 packed bytes
  }
  uint32_t guard = 1000000;
  while (!(SPI2R->SR & SR_TXC) && --guard) {}
  if (!guard) ok = false;
  SPI2R->CR1 = cr1 & ~CR1_SPE;                                     // restore for the Zephyr driver
  SPI2R->CFG1 = cfg1; SPI2R->CFG2 = cfg2; SPI2R->CR2 = cr2;
  SPI2R->IFCR = 0xFFFFFFFF;
  SPI2R->CR1 = cr1;
  return ok;
}

void setup() {
  Bridge.begin();
  Monitor.begin(115200);
  pinMode(SD_CS, OUTPUT); digitalWrite(SD_CS, HIGH);
  pinMode(TP_CS, OUTPUT); digitalWrite(TP_CS, HIGH);
  pinMode(LCD_BL, OUTPUT); digitalWrite(LCD_BL, HIGH);
  tft.begin(); tft.setRotation(1);
  delay(1500);
}

void loop() {
  tft.fillRect(0, 0, 10, 10, ILI9341_RED);  // a normal driver transfer first
  dumpRegs("after driver");
  for (int i = 0; i < W * H; i++) fb[i] = ((i / W) & 16) ? 0x1FF8 : 0xE007;  // swapped: blue / green bands

  for (uint32_t mbr : {3u, 2u, 1u}) {  // SPI kernel clock / 16, / 8, / 4
    tft.startWrite();
    tft.setAddrWindow(0, 0, W, H);  // leaves CS low and DC = data
    unsigned long t = micros();
    bool ok = directPush((const uint8_t *)fb, W * H * 2, mbr);
    unsigned long us = micros() - t;
    tft.endWrite();
    char line[90];
    snprintf(line, sizeof line, "direct push MBR=%lu: %s %lu us (%.1f Mpix/s)", (unsigned long)mbr,
             ok ? "ok" : "TIMEOUT", us, W * H / (float)us);
    say(line);
    tft.fillRect(0, 0, 10, 10, ILI9341_RED);  // driver still works afterwards?
    dumpRegs("driver again");
    delay(1500);
  }
  say("=== done");
  delay(8000);
}
