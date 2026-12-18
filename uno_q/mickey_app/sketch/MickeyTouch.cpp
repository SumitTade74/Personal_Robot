#include "MickeyTouch.h"

// STM32U585 GPIOB registers (non-secure). D13 = PB13 (SCK), D12 = PB14 (MISO), D11 = PB15 (MOSI).
static volatile uint32_t *const GPIOB_MODER = (uint32_t *)0x42020400;
static volatile uint32_t *const GPIOB_IDR   = (uint32_t *)0x42020410;
static volatile uint32_t *const GPIOB_BSRR  = (uint32_t *)0x42020418;
static const uint32_t P_SCK = 1UL << 13, P_MISO = 1UL << 14, P_MOSI = 1UL << 15;
static const uint32_t MODE_MASK = (3UL << 26) | (3UL << 28) | (3UL << 30);
static const uint32_t MODE_GPIO = (1UL << 26) | (1UL << 30);  // PB13, PB15 output; PB14 input

static inline void half() { delayMicroseconds(2); }

void MickeyTouch::begin() {
  pinMode(cs_, OUTPUT);
  digitalWrite(cs_, HIGH);
  pinMode(irq_, INPUT_PULLUP);
  readCh(0x90);  // one conversion with power-down bits 00: arms PENIRQ
}

// One 12-bit conversion. cmd bit 0/1 = power-down mode; the last command of a
// reading should end with 00 so PENIRQ works again.
int MickeyTouch::readCh(uint8_t cmd) {
  uint32_t saved = *GPIOB_MODER;
  *GPIOB_BSRR = (P_SCK | P_MOSI) << 16;
  *GPIOB_MODER = (saved & ~MODE_MASK) | MODE_GPIO;
  digitalWrite(cs_, LOW);
  half();
  for (int i = 7; i >= 0; i--) {
    *GPIOB_BSRR = ((cmd >> i) & 1) ? P_MOSI : (P_MOSI << 16);
    half(); *GPIOB_BSRR = P_SCK; half(); *GPIOB_BSRR = P_SCK << 16;
  }
  *GPIOB_BSRR = P_MOSI << 16;
  delayMicroseconds(6);  // conversion (BUSY)
  uint16_t v = 0;
  for (int i = 0; i < 16; i++) {
    *GPIOB_BSRR = P_SCK; half();
    v = (v << 1) | ((*GPIOB_IDR & P_MISO) ? 1 : 0);
    *GPIOB_BSRR = P_SCK << 16; half();
  }
  digitalWrite(cs_, HIGH);
  *GPIOB_MODER = saved;  // pins back to hardware SPI for the LCD
  return v >> 3;
}

bool MickeyTouch::pressed() { return digitalRead(irq_) == LOW; }

int MickeyTouch::pressure() {
  int z1 = readCh(0xB1), z2 = readCh(0xC0);  // ref on for z1, power down after z2
  int z = z1 + 4095 - z2;
  return z < 0 ? 0 : z;
}

static void sort5(int *v) {
  for (int i = 1; i < 5; i++)
    for (int j = i; j > 0 && v[j] < v[j - 1]; j--) { int t = v[j]; v[j] = v[j - 1]; v[j - 1] = t; }
}

bool MickeyTouch::readRaw(int &rx, int &ry) {
  lastPressure = pressure();
  if (lastPressure < zMin) return false;
  int xs[5], ys[5];
  readCh(0xD1);  // first sample after switching channels is noisy: drop it
  for (int i = 0; i < 5; i++) { xs[i] = readCh(0xD1); ys[i] = readCh(0x91); }
  if (pressure() < zMin) return false;  // lifted while sampling (also re-arms PENIRQ)
  sort5(xs); sort5(ys);
  if (xs[3] - xs[1] > maxSpread || ys[3] - ys[1] > maxSpread) return false;
  rx = xs[2]; ry = ys[2];
  return true;
}

void MickeyTouch::map(int rx, int ry, int &sx, int &sy) const {
  sx = (int)lroundf(cal_[0] * rx + cal_[1] * ry + cal_[2]);
  sy = (int)lroundf(cal_[3] * rx + cal_[4] * ry + cal_[5]);
}

void MickeyTouch::setCalibration(const float m[6]) {
  for (int i = 0; i < 6; i++) cal_[i] = m[i];
}

bool MickeyTouch::justReleased() {
  bool r = released_;
  released_ = false;
  return r;
}

bool MickeyTouch::read(int &sx, int &sy) {
  // PENIRQ alone misses light touches (its threshold is fixed in the chip), so
  // also measure the pressure; this costs about 0.2 ms.
  if (!pressed() && pressure() < zMin) {
    if (down_) { down_ = false; released_ = true; }
    return false;
  }
  unsigned long now = millis();
  if (!down_) { down_ = true; fresh_ = true; downAt_ = now; pendingSpike_ = false; return false; }
  if (now - downAt_ < settleMs) return false;  // finger still landing

  int rx, ry, x, y;
  if (!readRaw(rx, ry)) return false;
  map(rx, ry, x, y);

  if (fresh_) {  // first point of this press: nothing to smooth against
    fx_ = x; fy_ = y; fresh_ = false;
  } else {
    float dx = x - fx_, dy = y - fy_;
    if (dx * dx + dy * dy > (float)spikePx * spikePx) {
      // big jump: accept only if the next reading lands near it too
      if (!pendingSpike_ || abs(x - spikeX_) > spikePx / 2 || abs(y - spikeY_) > spikePx / 2) {
        pendingSpike_ = true; spikeX_ = x; spikeY_ = y;
        return false;
      }
      fx_ = x; fy_ = y;
    } else {
      fx_ = smooth * fx_ + (1 - smooth) * x;
      fy_ = smooth * fy_ + (1 - smooth) * y;
    }
  }
  pendingSpike_ = false;
  sx = (int)lroundf(fx_); sy = (int)lroundf(fy_);
  return true;
}
