// Types for the face (kept in a header so Arduino's generated prototypes can see them)
#pragma once
#include <Arduino.h>
#include <math.h>

// ---------- colours ----------
struct RGB { float r, g, b; };
static inline RGB hex(uint32_t h) { return {float(h >> 16 & 255), float(h >> 8 & 255), float(h & 255)}; }
static inline RGB mul(RGB a, float k) { return {a.r * k, a.g * k, a.b * k}; }
static inline uint8_t clamp8(float v) { return v < 0 ? 0 : v > 255 ? 255 : uint8_t(v); }
static inline uint16_t c565(RGB c) {
  return ((clamp8(c.r) & 0xF8) << 8) | ((clamp8(c.g) & 0xFC) << 3) | (clamp8(c.b) >> 3);
}
static inline float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static inline float sqf(float v) { return v * v; }

struct Box { int x0 = 320, y0 = 210, x1 = 0, y1 = 0; };

// ---------- CSS timing functions ----------
struct Bezier { float x1, y1, x2, y2; };
const Bezier EASE = {0.25f, 0.1f, 0.25f, 1}, EASE_OUT = {0, 0, 0.58f, 1}, EASE_IN_OUT = {0.42f, 0, 0.58f, 1};
const Bezier EYE_SIZE = {0.3f, 1.6f, 0.5f, 1}, EYE_MOVE = {0.3f, 1.7f, 0.5f, 1}, LID = {0.3f, 1.4f, 0.5f, 1};

static inline float bezier(const Bezier &b, float t) {
  if (t <= 0) return 0;
  if (t >= 1) return 1;
  float u = t;
  for (int i = 0; i < 8; i++) {
    float iu = 1 - u;
    float x = 3 * iu * iu * u * b.x1 + 3 * iu * u * u * b.x2 + u * u * u - t;
    float dx = 3 * iu * iu * b.x1 + 6 * iu * u * (b.x2 - b.x1) + 3 * u * u * (1 - b.x2);
    if (fabsf(x) < 1e-4f || fabsf(dx) < 1e-5f) break;
    u = clamp01(u - x / dx);
  }
  float iu = 1 - u;
  return 3 * iu * iu * u * b.y1 + 3 * iu * u * u * b.y2 + u * u * u;
}

struct Tween {
  float from = 0, to = 0;
  uint32_t start = 0;
  uint16_t dur = 1;
  const Bezier *curve = &EASE;
  float get(uint32_t now) const { return from + (to - from) * bezier(*curve, float(now - start) / dur); }
  void set(float target, uint32_t now, uint16_t ms, const Bezier &c) {
    if (target == to) return;
    from = get(now); to = target; start = now; dur = ms; curve = &c;
  }
  void jump(float v) { from = to = v; }
};

enum Mood { IDLE, HAPPY, LAUGH, SAD, ANGRY, SURPRISED, CONFUSED, SLEEPY, LOVE, MOOD_COUNT };
const char *NAMES[MOOD_COUNT] = {"idle", "happy", "laugh", "sad", "angry", "surprised", "confused", "sleepy", "love"};
enum RowAnim { ROW_NONE, ROW_LAUGH, ROW_SHAKE, ROW_BEAT };

struct EyeShape { float w, h, r, top, rot, bot, dy; };
struct MoodDef { EyeShape left, right; uint32_t color; const char *tag; RowAnim row; bool heart; };

struct Viseme { float w, h, r; uint16_t ms; uint8_t weight; };
