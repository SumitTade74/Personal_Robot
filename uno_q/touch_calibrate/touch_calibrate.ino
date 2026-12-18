// Touch calibration for the Waveshare 3.2" shield on the UNO Q (uses MickeyTouch).
// Starts with the saved calibration (in MickeyTouch) and goes straight to drawing.
// To calibrate again: keep a finger on the screen while the board starts.
// 1. Tap and hold each cross until it turns green: 4 corners, then the middle.
//    A tap that doesn't fit the others is asked for again.
// 2. Then draw: lines should follow your finger.
// The result goes to the screen and to the USB serial port (Bridge Monitor):
//   CAL a b c d e f   with  sx = a*rx + b*ry + c,  sy = d*rx + e*ry + f

#include <Arduino_RouterBridge.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <MickeyTouch.h>

const int LCD_CS = 10, LCD_DC = 7, LCD_RST = 8, LCD_BL = 9, SD_CS = 5;
const float MAX_ERR_PX = 12;  // a point further than this from the fit is retaken

Adafruit_ILI9341 tft(LCD_CS, LCD_DC, LCD_RST);
MickeyTouch touch;

const int N = 5;
const int TX[N] = {30, 290, 290, 30, 160}, TY[N] = {30, 30, 210, 210, 120};
int rawX[N], rawY[N];
float cal[6];
void drawMode(const char *note);

void say(const char *msg) {
  tft.fillRect(0, 150, 320, 24, ILI9341_BLACK);
  tft.setTextColor(ILI9341_WHITE); tft.setTextSize(2);
  int16_t x1, y1; uint16_t w, h;
  tft.getTextBounds(msg, 0, 0, &x1, &y1, &w, &h);
  tft.setCursor((320 - w) / 2, 154);
  tft.print(msg);
}

void crosshair(int x, int y, uint16_t c) {
  tft.drawFastHLine(x - 12, y, 25, c);
  tft.drawFastVLine(x, y - 12, 25, c);
  tft.drawCircle(x, y, 6, c);
}

void waitRelease() {  // 300 ms without any touch (gives up after 15 s)
  unsigned long start = millis(), t = millis();
  while (millis() - t < 300 && millis() - start < 15000) {
    if (touch.pressed() || touch.pressure() >= 100) t = millis();
    delay(5);
  }
}

// Hold still on the cross: average 12 steady readings.
void takePoint(int i) {
  crosshair(TX[i], TY[i], ILI9341_WHITE);
  for (;;) {
    long sx = 0, sy = 0; int n = 0, rx, ry;
    while (n < 12) {
      if (touch.readRaw(rx, ry)) { sx += rx; sy += ry; n++; }
      else if (n > 0 && touch.pressure() < touch.zMin / 2) { sx = sy = 0; n = 0; }  // lifted too early
      delay(10);
    }
    int cx = sx / n, cy = sy / n;
    bool tooClose = false;  // same spot as an earlier point: finger still down from before?
    for (int j = 0; j < i; j++)
      if (abs(cx - rawX[j]) < 400 && abs(cy - rawY[j]) < 400) tooClose = true;
    if (!tooClose) { rawX[i] = cx; rawY[i] = cy; break; }
    say("Lift, then tap the cross");
    waitRelease();
  }
  crosshair(TX[i], TY[i], ILI9341_GREEN);
  char line[40];
  snprintf(line, sizeof line, "point %d raw %d,%d", i, rawX[i], rawY[i]);
  Monitor.println(line);
  say("Lift your finger");
  waitRelease();
  crosshair(TX[i], TY[i], ILI9341_BLACK);
  say("Tap + hold the cross");
}

// Least-squares affine fit: [rx ry 1] -> sx and -> sy (3x3 normal equations).
bool solve3(double A[3][3], double b[3], double out[3]) {
  double M[3][4];
  for (int r = 0; r < 3; r++) { for (int c = 0; c < 3; c++) M[r][c] = A[r][c]; M[r][3] = b[r]; }
  for (int c = 0; c < 3; c++) {
    int p = c;
    for (int r = c + 1; r < 3; r++) if (fabs(M[r][c]) > fabs(M[p][c])) p = r;
    if (fabs(M[p][c]) < 1e-9) return false;
    for (int k = 0; k < 4; k++) { double t = M[c][k]; M[c][k] = M[p][k]; M[p][k] = t; }
    for (int r = 0; r < 3; r++) if (r != c) {
      double f = M[r][c] / M[c][c];
      for (int k = 0; k < 4; k++) M[r][k] -= f * M[c][k];
    }
  }
  for (int r = 0; r < 3; r++) out[r] = M[r][3] / M[r][r];
  return true;
}

bool fit(float m[6], int skip = -1) {
  double A[3][3] = {{0}}, bx[3] = {0}, by[3] = {0};
  for (int i = 0; i < N; i++) {
    if (i == skip) continue;
    double v[3] = {(double)rawX[i], (double)rawY[i], 1.0};
    for (int r = 0; r < 3; r++) {
      for (int c = 0; c < 3; c++) A[r][c] += v[r] * v[c];
      bx[r] += v[r] * TX[i]; by[r] += v[r] * TY[i];
    }
  }
  double ox[3], oy[3];
  if (!solve3(A, bx, ox) || !solve3(A, by, oy)) return false;
  for (int k = 0; k < 3; k++) { m[k] = ox[k]; m[3 + k] = oy[k]; }
  return true;
}

float errorAt(const float m[6], int i) {
  float sx = m[0] * rawX[i] + m[1] * rawY[i] + m[2], sy = m[3] * rawX[i] + m[4] * rawY[i] + m[5];
  return sqrtf((sx - TX[i]) * (sx - TX[i]) + (sy - TY[i]) * (sy - TY[i]));
}

void setup() {
  Bridge.begin();
  Monitor.begin(115200);
  pinMode(SD_CS, OUTPUT); digitalWrite(SD_CS, HIGH);
  pinMode(LCD_BL, OUTPUT); digitalWrite(LCD_BL, HIGH);
  tft.begin(); tft.setRotation(1);
  touch.begin();

  tft.fillScreen(ILI9341_BLACK);
  say("Hold screen to calibrate");
  bool recalibrate = false;
  for (unsigned long t = millis(); millis() - t < 2000; delay(20))
    if (touch.pressure() >= touch.zMin) recalibrate = true;
  if (!recalibrate) {
    drawMode("saved calibration");
    return;
  }
  say("Lift your finger");
  waitRelease();
  say("Tap + hold the cross");
  for (int i = 0; i < N; i++) takePoint(i);

  // Retake the worst point while one doesn't fit (at most 3 times).
  for (int round = 0; round < 3; round++) {
    fit(cal);
    int worst = 0; float worstErr = 0;
    for (int i = 0; i < N; i++) { float e = errorAt(cal, i); if (e > worstErr) { worstErr = e; worst = i; } }
    char line[48];
    snprintf(line, sizeof line, "fit worst point %d err %.1f px", worst, worstErr);
    Monitor.println(line);
    if (worstErr <= MAX_ERR_PX) break;
    say("Once more, please");
    delay(800);
    rawX[worst] = rawY[worst] = -10000;  // so the "too close" check ignores the old value
    takePoint(worst);
  }
  fit(cal);
  touch.setCalibration(cal);

  char line[120];
  snprintf(line, sizeof line, "CAL %.6f %.6f %.3f %.6f %.6f %.3f", cal[0], cal[1], cal[2], cal[3], cal[4], cal[5]);
  Monitor.println(line);

  char errs[80] = "", part[16];
  for (int i = 0; i < N; i++) { snprintf(part, sizeof part, "p%d %.1fpx ", i, errorAt(cal, i)); strncat(errs, part, sizeof errs - strlen(errs) - 1); }
  drawMode(errs);
}

void drawMode(const char *note) {
  tft.fillScreen(ILI9341_BLACK);
  tft.setTextSize(1); tft.setTextColor(ILI9341_YELLOW);
  tft.setCursor(4, 4); tft.print(note);
  tft.setTextColor(0x7C33);
  tft.setCursor(4, 228); tft.print("draw now - lines should follow your finger");
}

void loop() {
  static int lx = -1, ly = -1;
  int x, y;
  if (touch.read(x, y)) {
    x = constrain(x, 0, 319); y = constrain(y, 0, 239);
    if (lx >= 0) tft.drawLine(lx, ly, x, y, 0xFB54);
    tft.fillCircle(x, y, 2, 0xFB54);
    lx = x; ly = y;

  } else if (touch.justReleased()) {
    lx = -1;
  }
  delay(4);
}
