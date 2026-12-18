// MickeyTouch: XPT2046 resistive touch for the Waveshare 3.2" shield on the Arduino UNO Q.
//
// Why not the XPT2046_Touchscreen library: on the UNO Q's Zephyr core, hardware
// SPI does not read MISO (D12) correctly, so that library reports a firm press at
// random places. Here each reading briefly switches D13/D11/D12 (PB13/PB15/PB14)
// from the SPI peripheral to GPIO, clocks the chip by software, and switches them
// back, so the LCD keeps using fast hardware SPI. A reading takes well under 1 ms.
//
// Calibration is an affine map from raw to screen pixels (handles swapped/flipped
// axes and slight rotation):  sx = a*rx + b*ry + c,  sy = d*rx + e*ry + f.

#pragma once
#include <Arduino.h>

class MickeyTouch {
 public:
  MickeyTouch(int csPin = 4, int irqPin = 3) : cs_(csPin), irq_(irqPin) {}

  void begin();
  bool pressed();                                  // PENIRQ pin: firm touches only
  int pressure();                                  // 0 = not touched, firm press ~1000-3000
  bool readRaw(int &rx, int &ry);                  // one steady raw reading (median of 5)
  bool read(int &sx, int &sy);                     // calibrated, filtered screen position
  int lastPressure = 0;                            // pressure of the last readRaw() attempt
  bool justReleased();                             // true once after the finger lifts

  void setCalibration(const float m[6]);
  const float *calibration() const { return cal_; }
  void map(int rx, int ry, int &sx, int &sy) const;

  int zMin = 60;         // pressure needed to count as a touch. Measured: idle 0-26,
                         // light touch 35-222 (median ~70), normal ~1650.
  int maxSpread = 90;    // raw units: the 5 samples must agree this closely (light touches are noisier)
  uint16_t settleMs = 15;  // ignore readings this long after the finger lands
  float smooth = 0.5f;   // 0 = no smoothing, 0.9 = very smooth while dragging
  int spikePx = 45;      // a jump bigger than this is only accepted if the next reading agrees

 private:
  int readCh(uint8_t cmd);
  int cs_, irq_;
  // 5-point calibration of this shield on the UNO Q, 2026-12-18 (worst point 5.8 px)
  float cal_[6] = {-0.000969f, 0.087686f, -16.649f, -0.065935f, -0.002753f, 258.255f};
  bool down_ = false, fresh_ = false, released_ = false, pendingSpike_ = false;
  unsigned long downAt_ = 0;
  float fx_ = 0, fy_ = 0;
  int spikeX_ = 0, spikeY_ = 0;
};
