// Mickey's face on the Arduino UNO Q + Waveshare 3.2" TFT Touch Shield (ILI9341 320x240).
// Port of the ESP32 "Squishy" face (mac-assistant/robot_firmware), itself a port of
// the user's Mickey-squishy.html at half size: numbers are the design's pixels, U = 0.5.
//
// Linux (Python App) -> face:  Bridge.call("face", "<command>")
//   idle happy laugh sad angry surprised confused sleepy love   (neutral = idle, thinking = confused)
//   talk / quiet   mouth speaks while a reply plays
// Face -> Linux:  Bridge.notify("touch", "tap" | "hold")   short tap / press held ~1 s
// Without the Python App (nothing heard for 10 s), a tap shows the next mood, for testing.
//
// Two UNO Q workarounds (arduino:zephyr 1.1.0):
//  - pixels are pushed by writing the SPI2 registers directly (the Zephyr driver manages
//    ~3 Mbit/s whatever the clock; direct writes run at 40 MHz, 12x faster);
//  - touch is read by MickeyTouch (hardware SPI reads on MISO return garbage).

#include <Arduino_RouterBridge.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include "MickeyTouch.h"
#include "face.h"

const int LCD_CS = 10, LCD_DC = 7, LCD_RST = 8, LCD_BL = 9, SD_CS = 5;
Adafruit_ILI9341 tft(LCD_CS, LCD_DC, LCD_RST);
MickeyTouch touch;

constexpr int W = 320, H = 240;
constexpr int FB_H = 210;  // everything that animates lives above y = 210; the name is drawn once below
constexpr float U = 0.5f;
static float X(float xd) { return (xd - 400) * U + W / 2; }
static float Y(float yd) { return yd * U; }

// ---------- framebuffer + fast push ----------
static uint16_t fb[W * FB_H];  // RGB565, bytes swapped (display order) so rows can be streamed as-is

struct SpiRegs { volatile uint32_t CR1, CR2, CFG1, CFG2, IER, SR, IFCR, AUTOCR, TXDR; };
static SpiRegs *const SPI2R = (SpiRegs *)0x40003800;  // STM32U585 SPI2, non-secure

// Stream rows [y0, y1) x [x0, x1) of fb (x0 and x1 even) at 40 MHz, bypassing the Zephyr driver.
static void pushRect(int x0, int y0, int x1, int y1) {
  tft.startWrite();
  tft.setAddrWindow(x0, y0, x1 - x0, y1 - y0);  // leaves CS low and DC = data
  uint32_t cr1 = SPI2R->CR1, cr2 = SPI2R->CR2, cfg1 = SPI2R->CFG1, cfg2 = SPI2R->CFG2;
  SPI2R->CR1 = cr1 & ~1u;
  SPI2R->CFG1 = (cfg1 & ~((7u << 28) | 0x1Fu | (0xFu << 5))) | (1u << 28) | (3u << 5) | 7u;  // /4, packets of 4 bytes, 8-bit
  SPI2R->CFG2 = (cfg2 & ~(3u << 17)) | (1u << 17);  // simplex transmitter
  SPI2R->CR2 = 0;
  SPI2R->IFCR = 0xFFFFFFFF;
  SPI2R->CR1 = (cr1 & ~1u) | 1u;
  SPI2R->CR1 |= 1u << 9;  // CSTART
  int words = (x1 - x0) / 2;
  for (int y = y0; y < y1; y++) {
    const uint32_t *w = (const uint32_t *)&fb[y * W + x0];
    for (int i = 0; i < words; i++) {
      while (!(SPI2R->SR & 2u)) {}  // TXP: room for 4 bytes
      SPI2R->TXDR = w[i];
    }
  }
  uint32_t guard = 2000000;
  while (!(SPI2R->SR & (1u << 12)) && --guard) {}  // TXC
  SPI2R->CR1 = cr1 & ~1u;
  SPI2R->CFG1 = cfg1; SPI2R->CFG2 = cfg2; SPI2R->CR2 = cr2;
  SPI2R->IFCR = 0xFFFFFFFF;
  SPI2R->CR1 = cr1;
  tft.endWrite();
}

// Adafruit_GFX text into the framebuffer
class FbGfx : public Adafruit_GFX {
 public:
  FbGfx() : Adafruit_GFX(W, FB_H) {}
  void drawPixel(int16_t x, int16_t y, uint16_t c) override {
    if (x < 0 || y < 0 || x >= W || y >= FB_H) return;
    fb[y * W + x] = (c >> 8) | (c << 8);
  }
} canvas;


// Only the area that changed is cleared and sent each frame.
Box dirty, lastDirty;
static void touchBox(int x0, int y0, int x1, int y1) {
  dirty.x0 = max(0, min(dirty.x0, x0)); dirty.y0 = max(0, min(dirty.y0, y0));
  dirty.x1 = min(W, max(dirty.x1, x1)); dirty.y1 = min(FB_H, max(dirty.y1, y1));
}


// ---------- moods ----------

constexpr uint32_t BASE = 0xf2f5f7;
const MoodDef MOODS[MOOD_COUNT] = {
  //        w    h    r   top  rot  bot  dy
  {{150, 170, 44,   0,   0,   0,   0}, {150, 170, 44,   0,   0,   0,   0}, BASE, nullptr, ROW_NONE, false},   // idle
  {{160, 150, 50,   0,   0,  84,   0}, {160, 150, 50,   0,   0,  84,   0}, BASE, nullptr, ROW_NONE, false},   // happy
  {{160, 140, 50,   0,   0,  92,   0}, {160, 140, 50,   0,   0,  92,   0}, BASE, "HA HA", ROW_LAUGH, false},  // laugh
  {{140, 150, 44,  58, -18,   0,  18}, {140, 150, 44,  58, -18,   0,  18}, BASE, nullptr, ROW_NONE, false},   // sad
  {{150, 150, 40,  66,  20,   0,   0}, {150, 150, 40,  66,  20,   0,   0}, BASE, nullptr, ROW_NONE, false},   // angry
  {{172, 192, 70,   0,   0,   0,  -8}, {172, 192, 70,   0,   0,   0,  -8}, BASE, nullptr, ROW_NONE, false},   // surprised
  {{118, 128, 38,   0,   0,   0,   0}, {160, 184, 48,   0,   0,   0,   0}, BASE, "?", ROW_SHAKE, false},      // confused
  {{150, 170, 44, 128,   0,   0,  20}, {150, 170, 44, 128,   0,   0,  20}, BASE, "z z", ROW_NONE, false},    // sleepy
  {{150, 150,  0,   0,   0,   0,   0}, {150, 150,  0,   0,   0,   0,   0}, 0xff6fa5, nullptr, ROW_BEAT, true}, // love
};

Mood mood = IDLE;
uint32_t moodStart = 0;
bool talking = false;

struct Eye { Tween w, h, r, top, rot, bot, tx, ty, sx, sy, cr, cg, cb; } eyes[2];
float gx = 0, gy = 0;
bool squash = false;
uint32_t unsquashAt = 0;

void applyState(uint32_t now) {
  const MoodDef &m = MOODS[mood];
  RGB c = hex(m.color);
  for (int i = 0; i < 2; i++) {
    const EyeShape &p = i ? m.right : m.left;
    Eye &e = eyes[i];
    e.w.set(p.w, now, 280, EYE_SIZE);
    e.h.set(p.h, now, 280, EYE_SIZE);
    e.r.set(p.r, now, 280, EASE);
    e.top.set(p.top, now, 300, LID);
    e.rot.set(p.rot * (i ? -1 : 1), now, 300, EASE);
    e.bot.set(p.bot, now, 300, LID);
    e.tx.set(gx, now, 240, EYE_MOVE);
    e.ty.set(gy + p.dy, now, 240, EYE_MOVE);
    e.sx.set(squash ? 1.16f : 1, now, 240, EYE_MOVE);
    e.sy.set(squash ? 0.86f : 1, now, 240, EYE_MOVE);
    e.cr.set(c.r, now, 300, EASE);
    e.cg.set(c.g, now, 300, EASE);
    e.cb.set(c.b, now, 300, EASE);
  }
}

void move(float x, float y, uint32_t now) {
  gx = x; gy = y;
  squash = true;
  unsquashAt = now + 150;
  applyState(now);
}

void setMood(Mood m) {
  uint32_t now = millis();
  mood = m;
  moodStart = now;
  move(0, 0, now);
}

// ---------- the heart (the design's clip-path, flattened) ----------
constexpr int HEART_PTS = 60;
float heartX[HEART_PTS], heartY[HEART_PTS];

void buildHeart() {
  const float seg[6][8] = {
    {75, 140, 20, 100, 0, 70, 0, 42},  {0, 42, 0, 18, 18, 0, 42, 0},
    {42, 0, 58, 0, 70, 10, 75, 22},    {75, 22, 80, 10, 92, 0, 108, 0},
    {108, 0, 132, 0, 150, 18, 150, 42}, {150, 42, 150, 70, 130, 100, 75, 140},
  };
  int n = 0;
  for (auto &s : seg)
    for (int k = 0; k < 10; k++) {
      float t = k / 10.0f, it = 1 - t;
      heartX[n] = it * it * it * s[0] + 3 * it * it * t * s[2] + 3 * it * t * t * s[4] + t * t * t * s[6];
      heartY[n++] = it * it * it * s[1] + 3 * it * it * t * s[3] + 3 * it * t * t * s[5] + t * t * t * s[7];
    }
}

static bool inHeart(float x, float y) {
  bool in = false;
  for (int i = 0, j = HEART_PTS - 1; i < HEART_PTS; j = i++)
    if ((heartY[i] > y) != (heartY[j] > y) &&
        x < (heartX[j] - heartX[i]) * (y - heartY[i]) / (heartY[j] - heartY[i]) + heartX[i])
      in = !in;
  return in;
}

// ---------- eyes with their glow ----------
constexpr int GM = 16;    // glow margin in screen px
constexpr int BUF = 140;  // per-eye buffer side (largest eye incl. squash/beat + glow fits)
uint8_t cov[BUF * BUF], blurA[BUF * BUF / 4], blurB[BUF * BUF / 4];

static void blurH(const uint8_t *s, uint8_t *d, int w, int h) {
  for (int y = 0; y < h; y++) {
    const uint8_t *row = s + y * w;
    uint8_t *o = d + y * w;
    int sum = row[0] + (w > 1 ? row[1] : 0);
    for (int x = 0; x < w; x++) {
      if (x + 2 < w) sum += row[x + 2];
      if (x - 3 >= 0) sum -= row[x - 3];
      o[x] = sum / 5;
    }
  }
}
static void blurV(const uint8_t *s, uint8_t *d, int w, int h) {
  for (int x = 0; x < w; x++) {
    int sum = s[x] + (h > 1 ? s[w + x] : 0);
    for (int y = 0; y < h; y++) {
      if (y + 2 < h) sum += s[(y + 2) * w + x];
      if (y - 3 >= 0) sum -= s[(y - 3) * w + x];
      d[y * w + x] = sum / 5;
    }
  }
}

static float seg(float p, float a, float b) { return clamp01((p - a) / (b - a)); }

float blinkScale(uint32_t now) {  // blink 4.6 s: 93% 1, 96% 0.06, 100% 1
  float p = (now % 4600) / 4600.0f;
  if (p < 0.93f) return 1;
  if (p < 0.96f) return 1 - 0.94f * bezier(EASE, seg(p, 0.93f, 0.96f));
  return 0.06f + 0.94f * bezier(EASE, seg(p, 0.96f, 1));
}

void rowTransform(uint32_t now, float &dx, float &dy, float &scale) {
  dx = dy = 0; scale = 1;
  switch (MOODS[mood].row) {
    case ROW_LAUGH: {
      float p = (now % 320) / 320.0f;
      dy = -14 * bezier(EASE_IN_OUT, p < 0.5f ? p * 2 : 2 - p * 2);
      break;
    }
    case ROW_SHAKE: {
      uint32_t t = now - moodStart;
      if (t < 1500) {
        float p = (t % 500) / 500.0f;
        if (p < 0.25f) dx = -10 * bezier(EASE_IN_OUT, seg(p, 0, 0.25f));
        else if (p < 0.75f) dx = -10 + 20 * bezier(EASE_IN_OUT, seg(p, 0.25f, 0.75f));
        else dx = 10 - 10 * bezier(EASE_IN_OUT, seg(p, 0.75f, 1));
      }
      break;
    }
    case ROW_BEAT: {
      float p = (now % 1100) / 1100.0f;
      if (p < 0.15f) scale = 1 + 0.12f * bezier(EASE_IN_OUT, seg(p, 0, 0.15f));
      else if (p < 0.30f) scale = 1.12f - 0.12f * bezier(EASE_IN_OUT, seg(p, 0.15f, 0.30f));
      else if (p < 0.45f) scale = 1 + 0.08f * bezier(EASE_IN_OUT, seg(p, 0.30f, 0.45f));
      else scale = 1.08f - 0.08f * bezier(EASE_IN_OUT, seg(p, 0.45f, 1));
      break;
    }
    default: break;
  }
}

void drawEye(int i, uint32_t now, float rowDx, float rowDy, float rowScale, float blink) {
  Eye &e = eyes[i];
  float w = e.w.get(now), h = e.h.get(now), r = min(e.r.get(now), min(w, h) / 2);
  float top = e.top.get(now), rot = e.rot.get(now) * (float)DEG_TO_RAD, bot = e.bot.get(now);
  float kx = U * rowScale * e.sx.get(now), ky = U * rowScale * e.sy.get(now) * blink;
  float slotX = i ? 530 : 270;
  float cx = X(400 + (slotX - 400) * rowScale + rowDx + e.tx.get(now) * rowScale);
  float cy = Y(192 + rowDy + e.ty.get(now) * rowScale);
  RGB col = {e.cr.get(now), e.cg.get(now), e.cb.get(now)};
  bool heart = MOODS[mood].heart;

  int hw = ceilf(w / 2 * kx) + GM, hh = ceilf(h / 2 * ky) + GM;
  int bw = min(2 * hw, BUF) & ~1, bh = min(2 * hh, BUF) & ~1;
  int x0 = lroundf(cx) - bw / 2, y0 = lroundf(cy) - bh / 2;
  touchBox(x0, y0, x0 + bw, y0 + bh);

  // 1. anti-aliased coverage of the eye, minus the lids
  float ikx = 1 / kx, iky = 1 / ky, k = min(kx, ky);
  float tanR = tanf(rot), cosR = cosf(rot), lidH = top / max(cosR, 0.2f);
  float topLow = -h / 2 - 2 + top + fabsf(w / 2 * tanR) + 2 * iky;
  float botHigh = h / 2 - 0.7f * bot - 2 * iky;
  for (int by = 0; by < bh; by++) {
    uint8_t *out = cov + by * bw;
    float ly = (y0 + by + 0.5f - cy) * iky;
    if (fabsf(ly) > h / 2 + 2 * iky) { memset(out, 0, bw); continue; }
    bool lidT = top > 0.5f && ly < topLow, lidB = bot > 0.5f && ly > botHigh;
    float qy = fabsf(ly) - h / 2 + r;
    for (int bx = 0; bx < bw; bx++) {
      float lx = (x0 + bx + 0.5f - cx) * ikx;
      if (fabsf(lx) > w / 2 + 2 * ikx) { out[bx] = 0; continue; }
      float c;
      if (heart) c = inHeart(lx + w / 2, ly + h / 2) ? 1 : 0;
      else {
        float qx = fabsf(lx) - w / 2 + r, d;
        if (qx <= 0 && qy <= 0) d = max(qx, qy) - r;
        else if (qx <= 0) d = qy - r;
        else if (qy <= 0) d = qx - r;
        else d = sqrtf(qx * qx + qy * qy) - r;
        c = clamp01(0.5f - d * k);
      }
      if (c > 0 && lidT) {
        float edge = -h / 2 - 2 + top + lx * tanR;
        float below = (edge - ly) * cosR * k;
        float inside = (ly - (edge - lidH)) * cosR * k;
        c *= 1 - clamp01(0.5f + below) * clamp01(0.5f + inside);
      }
      if (c > 0 && lidB) {
        float rx = 0.7f * w, ry = bot / 2, t = lx / rx;
        float edge = h / 2 - 0.7f * bot + ry * (1 - sqrtf(max(0.0f, 1 - t * t)));
        c *= 1 - clamp01(0.5f + (ly - edge) * k);
      }
      out[bx] = c * 255;
    }
  }

  // 2. glow: coverage at half resolution, blurred 3 times
  int gw = bw / 2, gh = bh / 2;
  for (int y = 0; y < gh; y++)
    for (int x = 0; x < gw; x++) {
      const uint8_t *c0 = cov + (2 * y) * bw + 2 * x;
      blurA[y * gw + x] = (c0[0] + c0[1] + c0[bw] + c0[bw + 1]) >> 2;
    }
  for (int pass = 0; pass < 3; pass++) {
    blurH(blurA, blurB, gw, gh);
    blurV(blurB, blurA, gw, gh);
  }

  // 3. colour: eye + 33% glow on black, through a lookup table
  uint16_t lut[256];
  for (int v = 0; v < 256; v++) {
    uint16_t c = c565(mul(col, v / 255.0f));
    lut[v] = (c >> 8) | (c << 8);
  }
  for (int by = 0; by < bh; by++) {
    int y = y0 + by;
    if (y < 0 || y >= FB_H) continue;
    int gy0 = by >> 1, gy1 = min(gy0 + (by & 1), gh - 1);
    for (int bx = 0; bx < bw; bx++) {
      int x = x0 + bx;
      if (x < 0 || x >= W) continue;
      int gx0 = bx >> 1, gx1 = min(gx0 + (bx & 1), gw - 1);
      int g = (blurA[gy0 * gw + gx0] + blurA[gy0 * gw + gx1] + blurA[gy1 * gw + gx0] + blurA[gy1 * gw + gx1]) / 12;
      int c = cov[by * bw + bx];
      int v = c + ((g * (255 - c)) >> 8);
      if (v > 1) fb[y * W + x] = lut[v];
    }
  }
}

// ---------- the mouth (only while speaking) ----------
const Viseme VISEMES[] = {
  {80, 54, 30, 90, 12}, {108, 30, 15, 80, 12}, {92, 20, 10, 75, 10}, {52, 58, 26, 95, 7},
  {38, 40, 19, 85, 5},  {92, 6, 3, 80, 7},     {84, 14, 7, 75, 4},   {72, 24, 12, 60, 35},
  {70, 10, 5, 70, 8},   // rest
};
const Viseme *viseme = nullptr;
uint32_t nextViseme = 0;
int visemeCount = 0;
Tween mouthW, mouthH, mouthR, mouthOp;

void pickViseme(uint32_t now) {
  if (random(100) < 3) { viseme = &VISEMES[8]; nextViseme = now + 240; }
  else {
    int r = random(100);
    for (auto &v : VISEMES) { if (r < v.weight) { viseme = &v; break; } r -= v.weight; }
    nextViseme = now + viseme->ms;
  }
  if (++visemeCount % 9 == 0) move(random(-15, 16), random(-7, 8), now);
  mouthW.set(viseme->w, now, 70, EASE_OUT);
  mouthH.set(viseme->h, now, 70, EASE_OUT);
  mouthR.set(viseme->r, now, 70, EASE_OUT);
}

void drawMouth(uint32_t now) {
  if (talking && now >= nextViseme) pickViseme(now);
  mouthOp.set(talking ? 1 : 0, now, 200, EASE);
  if (!talking && mouthOp.get(now) < 0.01f) { mouthW.jump(70); mouthH.jump(10); mouthR.jump(5); }
  float op = mouthOp.get(now);
  if (op < 0.01f) return;

  RGB col = {eyes[0].cr.get(now), eyes[0].cg.get(now), eyes[0].cb.get(now)};
  float cx = X(400), cy = Y(362);
  float hw = mouthW.get(now) * U / 2, hh = mouthH.get(now) * U / 2;
  float rr = min(mouthR.get(now) * U, min(hw, hh));
  float band = 6 * U, sigma = 8 * U, reach = 16 * U;
  uint16_t lut[256];
  for (int v = 0; v < 256; v++) {
    uint16_t c = c565(mul(col, v / 255.0f * op));
    lut[v] = (c >> 8) | (c << 8);
  }
  static uint8_t glowLut[64];
  static bool glowReady = false;
  if (!glowReady) {
    for (int i = 0; i < 64; i++) glowLut[i] = 255 * 0.53f * expf(-sqf(i / 8.0f) / (2 * sigma * sigma));
    glowReady = true;
  }
  int ya = max(0, int(cy - hh - reach)), yb = min(FB_H - 1, int(cy + hh + reach));
  int xa = max(0, int(cx - hw - reach)), xb = min(W - 1, int(cx + hw + reach));
  touchBox(xa, ya, xb + 1, yb + 1);
  for (int y = ya; y <= yb; y++) {
    float qy = fabsf(y + 0.5f - cy) - hh + rr;
    for (int x = xa; x <= xb; x++) {
      float qx = fabsf(x + 0.5f - cx) - hw + rr, d;
      if (qx <= 0 && qy <= 0) d = max(qx, qy) - rr;
      else if (qx <= 0) d = qy - rr;
      else if (qy <= 0) d = qx - rr;
      else d = sqrtf(qx * qx + qy * qy) - rr;
      if (d >= reach) continue;
      int v;
      if (d <= -0.5f) v = d > -band ? 166 : 255;  // inset 6px rgba(0,0,0,.35)
      else {
        float fill = clamp01(0.5f - d);
        int g = d > 0 ? glowLut[min(63, int(d * 8))] : 0;
        v = fill * 166 + g * (1 - fill);
      }
      if (v > 1) fb[y * W + x] = lut[v];
    }
  }
}

// ---------- text ----------
void drawSpaced(Adafruit_GFX &g, const char *s, int cx, int y, int size, int spacing, uint16_t color, bool track) {
  int cw = 6 * size;  // built-in font: 5 px glyph + 1 px gap, scaled
  int n = strlen(s), w = n * cw + (n - 1) * spacing - size;
  int x = cx - w / 2;
  if (track) touchBox(x, y, x + w, y + 8 * size);
  g.setTextSize(size);
  g.setTextColor(color);
  for (const char *p = s; *p; p++) { g.drawChar(x, y, *p, color, color, size); x += cw + spacing; }
}

void drawText(uint32_t now) {
  const MoodDef &m = MOODS[mood];
  if (!m.tag) return;
  float p = (now % 2000) / 2000.0f;
  float t = bezier(EASE_IN_OUT, p < 0.5f ? p * 2 : 2 - p * 2);
  RGB c = {eyes[0].cr.get(now), eyes[0].cg.get(now), eyes[0].cb.get(now)};
  drawSpaced(canvas, m.tag, W / 2, Y(36 - 8 * t), 2, 2, c565(mul(c, 1 - 0.3f * t)), true);
}

// ---------- one frame ----------
uint32_t drawUs = 0, pushUs = 0;

void renderFrame() {
  uint32_t drawStart = micros();
  uint32_t now = millis();
  if (squash && now >= unsquashAt) { squash = false; applyState(now); }
  static uint32_t nextWander = 0;
  if (now >= nextWander) {
    nextWander = now + 1900;
    if (mood == IDLE && !talking) {
      const int spots[7][2] = {{0, 0}, {-80, -10}, {80, 10}, {-60, 30}, {60, -30}, {0, -25}, {0, 0}};
      int s = random(7);
      move(spots[s][0], spots[s][1], now);
    }
  }
  // clear what was drawn last frame
  for (int y = lastDirty.y0; y < lastDirty.y1; y++)
    memset(&fb[y * W + lastDirty.x0], 0, (lastDirty.x1 - lastDirty.x0) * 2);
  dirty = Box();
  float dx, dy, scale;
  rowTransform(now, dx, dy, scale);
  float blink = blinkScale(now);
  drawEye(0, now, dx, dy, scale, blink);
  drawEye(1, now, dx, dy, scale, blink);
  drawMouth(now);
  drawText(now);
  uint32_t t0 = micros();
  drawUs += t0 - drawStart;
  Box send = dirty;  // this frame's drawing plus last frame's (to erase it)
  send.x0 = min(send.x0, lastDirty.x0) & ~1; send.y0 = min(send.y0, lastDirty.y0);
  send.x1 = min(W, (max(send.x1, lastDirty.x1) + 1) & ~1); send.y1 = max(send.y1, lastDirty.y1);
  if (send.x1 > send.x0 && send.y1 > send.y0) pushRect(send.x0, send.y0, send.x1, send.y1);
  lastDirty = dirty;
  lastDirty.x0 &= ~1; lastDirty.x1 = min(W, (lastDirty.x1 + 1) & ~1);
  pushUs += micros() - t0;
}

// ---------- commands from Linux ----------
uint32_t lastHeard = 0;  // when the Python App last talked to us (0 = never)

bool command(String c) {
  c.trim(); c.toLowerCase();
  if (c == "talk") talking = true;
  else if (c == "quiet") talking = false;
  else if (c == "neutral") setMood(IDLE);
  else if (c == "thinking") setMood(CONFUSED);
  else {
    for (int i = 0; i < MOOD_COUNT; i++)
      if (c == NAMES[i]) { setMood(Mood(i)); return true; }
    return false;
  }
  return true;
}

bool onFace(String c) {
  lastHeard = millis() | 1;
  return command(c);
}

// ---------- touch: short tap / long hold ----------
void handleTouch() {
  static bool down = false, holdSent = false;
  static uint32_t downAt = 0, lastEvent = 0;
  int sx, sy;
  bool now = touch.read(sx, sy);
  uint32_t t = millis();
  if (now && !down) { down = true; holdSent = false; downAt = t; }
  if (down && now && !holdSent && t - downAt >= 1000) {  // long press
    holdSent = true;
    Bridge.notify("touch", "hold");
    Monitor.println("touch hold");
  }
  if (down && touch.justReleased()) {
    down = false;
    if (!holdSent && t - lastEvent > 200) {  // short tap
      lastEvent = t;
      move(gx, gy, t);  // a little squish so the tap feels answered
      Bridge.notify("touch", "tap");
      Monitor.println("touch tap");
      if (!lastHeard || t - lastHeard > 10000) setMood(Mood((mood + 1) % MOOD_COUNT));  // standalone test
    }
  }
}

void setup() {
  Bridge.begin();
  Monitor.begin(115200);
  pinMode(SD_CS, OUTPUT); digitalWrite(SD_CS, HIGH);
  pinMode(LCD_BL, OUTPUT); digitalWrite(LCD_BL, HIGH);
  tft.begin();
  tft.setRotation(1);
  tft.fillScreen(ILI9341_BLACK);
  touch.begin();
  Bridge.provide_safe("face", onFace);

  // the name never changes: drawn once, straight to the screen, below the animated area
  drawSpaced(tft, "MICKEY", W / 2, H - 11 - 7, 1, 4, c565(hex(0x7d8798)), false);
  memset(fb, 0, sizeof fb);
  pushRect(0, 0, W, FB_H);
  buildHeart();
  randomSeed(micros());
  RGB c = hex(BASE);
  for (auto &e : eyes) {
    const EyeShape &p = MOODS[IDLE].left;
    e.w.jump(p.w); e.h.jump(p.h); e.r.jump(p.r); e.top.jump(0); e.rot.jump(0); e.bot.jump(0);
    e.tx.jump(0); e.ty.jump(0); e.sx.jump(1); e.sy.jump(1); e.cr.jump(c.r); e.cg.jump(c.g); e.cb.jump(c.b);
  }
  mouthW.jump(70); mouthH.jump(10); mouthR.jump(5); mouthOp.jump(0);
  setMood(IDLE);
  Monitor.println("Mickey face ready");
}

void loop() {
  static uint32_t frames = 0, fpsStart = millis();
  uint32_t start = millis();
  handleTouch();
  renderFrame();
  if (++frames == 150) {
    char line[80];
    snprintf(line, sizeof line, "%.1f fps (draw %lu ms, send %lu ms per frame)",
             frames * 1000.0f / (millis() - fpsStart), drawUs / frames / 1000, pushUs / frames / 1000);
    Monitor.println(line);
    drawUs = pushUs = 0; frames = 0; fpsStart = millis();
  }
  uint32_t spent = millis() - start;
  if (spent < 33) delay(33 - spent);  // ~30 fps cap
}
