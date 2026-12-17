"""Mickey's "Squishy" face, ported from Mickey-squishy.html to pygame.

Everything is drawn on the HTML's 800x480 stage; the window scales it to the
display. Shapes, colours, timings and easing curves are copied from the HTML.
Times are in seconds from time.monotonic(), passed in so previews can fake them.
"""

from __future__ import annotations

import math
import random
from pathlib import Path

import pygame

W, H = 800, 480
BG = (0, 0, 0)
BASE = "#f2f5f7"
NAME_COLOR = (0x7D, 0x87, 0x98)

# Layout of the HTML flex column: row (210) + gap 34 + mouth box (62), centred.
SLOT_X = (270, 530)
ROW_X, ROW_Y = 400, 192
MOUTH_C = (400, 362)

D = dict(w=150, h=170, r=44, top=0, rot=0, bot=0, dy=0)
M = {
    "idle": {},
    "happy": dict(w=160, h=150, r=50, bot=84),
    "laugh": dict(w=160, h=140, r=50, bot=92, tag="HA HA", row="laugh"),
    "sad": dict(w=140, h=150, top=58, rot=-18, dy=18),
    "angry": dict(w=150, h=150, r=40, top=66, rot=20),
    "surprised": dict(w=172, h=192, r=70, dy=-8),
    "confused": dict(left=dict(w=118, h=128, r=38), right=dict(w=160, h=184, r=48), tag="?", row="shake"),
    "sleepy": dict(top=128, dy=20, tag="z z"),
    "love": dict(w=150, h=150, r=0, heart=True, color="#ff6fa5", row="beat"),
}
MOODS = list(M)
ALIASES = {"neutral": "idle", "thinking": "confused"}
WANDER = [(0, 0), (-80, -10), (80, 10), (-60, 30), (60, -30), (0, -25), (0, 0)]


def _all(rx, ry=None):
    return (rx, rx if ry is None else ry) * 4


# Mouth visemes: width, height, corner radii (tl, tr, br, bl as x,y pairs). "50%" = ellipse.
V = {
    "rest": (70, 10, _all(5)),
    "A": (80, 54, _all(28, 32)),
    "E": (108, 30, _all(15)),
    "I": (92, 20, _all(10)),
    "O": (52, 58, _all(26, 29)),
    "U": (38, 40, _all(19, 20)),
    "M": (92, 6, _all(3)),
    "F": (84, 14, (4, 4, 4, 4, 10, 10, 10, 10)),
    "C": (72, 24, _all(12)),
}
TALK_TEXT = "hi there how are you doing today i am mickey your little desk buddy, nice to see you!"


def viseme_for(c: str) -> tuple[str, int]:
    """Same letter-to-mouth table as speak() in the HTML (shape, ms)."""
    if c in "aáà": return "A", 90
    if c in "eé": return "E", 80
    if c in "iy": return "I", 75
    if c == "o": return "O", 95
    if c in "uwq": return "U", 85
    if c in "mbp": return "M", 80
    if c in "fv": return "F", 75
    if c == " ": return "rest", 70
    if c in ".,!?;:": return "rest", 240
    return "C", 60


def hex_rgb(s: str) -> tuple[int, int, int]:
    s = s.lstrip("#")
    return tuple(int(s[i:i + 2], 16) for i in (0, 2, 4))


class CubicBezier:
    """CSS cubic-bezier() timing function."""

    def __init__(self, x1, y1, x2, y2):
        self.cx = 3 * x1; self.bx = 3 * (x2 - x1) - self.cx; self.ax = 1 - self.cx - self.bx
        self.cy = 3 * y1; self.by = 3 * (y2 - y1) - self.cy; self.ay = 1 - self.cy - self.by

    def _x(self, t): return ((self.ax * t + self.bx) * t + self.cx) * t
    def _y(self, t): return ((self.ay * t + self.by) * t + self.cy) * t

    def __call__(self, u: float) -> float:
        if u <= 0: return 0.0
        if u >= 1: return 1.0
        t = u
        for _ in range(8):  # Newton
            err = self._x(t) - u
            if abs(err) < 1e-5: return self._y(t)
            d = (3 * self.ax * t + 2 * self.bx) * t + self.cx
            if abs(d) < 1e-6: break
            t -= err / d
        lo, hi, t = 0.0, 1.0, u  # bisection fallback
        for _ in range(30):
            if self._x(t) < u: lo = t
            else: hi = t
            t = (lo + hi) / 2
        return self._y(t)


EASE = CubicBezier(.25, .1, .25, 1)
EASE_OUT = CubicBezier(0, 0, .58, 1)
EASE_IN_OUT = CubicBezier(.42, 0, .58, 1)
SIZE = CubicBezier(.3, 1.6, .5, 1)   # eye width/height, 280 ms
MOVE = CubicBezier(.3, 1.7, .5, 1)   # eye translate/scale, 240 ms
LID = CubicBezier(.3, 1.4, .5, 1)    # lids, 300 ms


class Tween:
    """A CSS transition: changing the target starts from the current value."""

    def __init__(self, value, dur, ease):
        self.a = self.b = value
        self.t0, self.dur, self.ease = -1e9, dur, ease

    def get(self, now):
        u = (now - self.t0) / self.dur
        if u >= 1: return self.b
        k = self.ease(max(0.0, u))
        if isinstance(self.b, tuple):
            return tuple(a + (b - a) * k for a, b in zip(self.a, self.b))
        return self.a + (self.b - self.a) * k

    def set(self, value, now):
        if value != self.b:
            self.a, self.b, self.t0 = self.get(now), value, now


def keyframes(t, period, frames, ease=EASE_IN_OUT, iterations=None):
    """A CSS @keyframes animation: frames are (fraction, value)."""
    if iterations is not None and t >= period * iterations:
        return frames[-1][1]
    u = (t % period) / period
    for (p0, v0), (p1, v1) in zip(frames, frames[1:]):
        if u <= p1:
            return v0 + (v1 - v0) * (ease((u - p0) / (p1 - p0)) if p1 > p0 else 1)
    return frames[-1][1]


BLINK = [(0, 1), (.93, 1), (.96, .06), (1, 1)]
LAUGH = [(0, 0), (.5, -14), (1, 0)]
SHAKE = [(0, 0), (.25, -10), (.75, 10), (1, 0)]
BEAT = [(0, 1), (.15, 1.12), (.3, 1), (.45, 1.08), (1, 1)]
FLOAT = [(0, 0), (.5, 1), (1, 0)]

_ARC = [(math.cos(a), math.sin(a)) for a in (i * (math.pi / 2) / 11 for i in range(12))]


def rrect_points(x, y, w, h, rad):
    """Outline of a rectangle with elliptical corners, like CSS border-radius."""
    tlx, tly, trx, try_, brx, bry, blx, bly = [max(0.0, r) for r in rad]
    f = 1.0
    for s, side in ((tlx + trx, w), (blx + brx, w), (tly + bly, h), (try_ + bry, h)):
        if s > side > 0:
            f = min(f, side / s)
    tlx, tly, trx, try_, brx, bry, blx, bly = [r * f for r in (tlx, tly, trx, try_, brx, bry, blx, bly)]
    pts = []
    pts += [(x + tlx - tlx * c, y + tly - tly * s) for c, s in _ARC]
    pts += [(x + w - trx + trx * s, y + try_ - try_ * c) for c, s in _ARC]
    pts += [(x + w - brx + brx * c, y + h - bry + bry * s) for c, s in _ARC]
    pts += [(x + blx - blx * s, y + h - bly + bly * c) for c, s in _ARC]
    return pts


def _heart_points(n=24):
    """The HTML's clip-path heart (150 x 140 box) as a polygon."""
    segs = [((75, 140), (20, 100), (0, 70), (0, 42)), ((0, 42), (0, 18), (18, 0), (42, 0)),
            ((42, 0), (58, 0), (70, 10), (75, 22)), ((75, 22), (80, 10), (92, 0), (108, 0)),
            ((108, 0), (132, 0), (150, 18), (150, 42)), ((150, 42), (150, 70), (130, 100), (75, 140))]
    pts = []
    for p0, p1, p2, p3 in segs:
        for i in range(n):
            t = i / n; u = 1 - t
            pts.append(tuple(u**3 * a + 3 * u * u * t * b + 3 * u * t * t * c + t**3 * d
                             for a, b, c, d in zip(p0, p1, p2, p3)))
    return pts


HEART = _heart_points()
FONT_DIR = Path(__file__).parent / "assets" / "fonts"


def _font(file: str, px: int) -> pygame.font.Font:
    p = FONT_DIR / file
    return pygame.font.Font(str(p) if p.exists() else None, px if p.exists() else round(px * 1.35))


def spaced_text(font, text, color, spacing):
    """Text with CSS letter-spacing."""
    glyphs = [font.render(ch, True, color) for ch in text]
    s = pygame.Surface((sum(g.get_width() + spacing for g in glyphs) - spacing, font.get_height()), pygame.SRCALPHA)
    x = 0
    for g in glyphs:
        s.blit(g, (x, 0)); x += g.get_width() + spacing
    return s


def glow(img, color, blur, alpha):
    """Soft coloured halo around a shape (CSS drop-shadow / box-shadow 0 0 blur).
    Like CSS it uses only the shape's outline (alpha), not its colours."""
    w, h = img.get_size()
    mask = img.copy()
    mask.fill((255, 255, 255, 0), special_flags=pygame.BLEND_RGBA_MAX)  # rgb -> white, alpha kept
    mask.fill((*color, 255), special_flags=pygame.BLEND_RGBA_MULT)      # white -> colour
    big = pygame.Surface((w + 2 * blur, h + 2 * blur), pygame.SRCALPHA)
    big.fill((*color, 0))
    big.blit(mask, (blur, blur))
    k = max(2, blur // 2)
    small = pygame.transform.smoothscale(big, (max(1, big.get_width() // k), max(1, big.get_height() // k)))
    small = pygame.transform.smoothscale(small, (small.get_width() * 2, small.get_height() * 2))
    out = pygame.transform.smoothscale(small, big.get_size())
    out.set_alpha(alpha)
    return out


class Face:
    def __init__(self, now: float, ss: int = 2, show_glow: bool = True, rng: random.Random | None = None):
        pygame.font.init()
        self.ss, self.show_glow, self.rng = ss, show_glow, rng or random.Random()
        self.t0 = now
        self.mood, self.gx, self.gy = "idle", 0, 0
        self.squash, self._unsquash_at = False, None
        self.vis, self.talking, self._seq, self._vis_next, self._vis_count = None, False, [], 0.0, 0
        self._row, self._row_t0 = None, now
        self._next_wander = now + 1.9
        self.heart = [False, False]
        self.eyes = [dict(
            w=Tween(150, .28, SIZE), h=Tween(170, .28, SIZE), r=Tween(44, .28, EASE),
            col=Tween(hex_rgb(BASE), .3, EASE),
            tx=Tween(0, .24, MOVE), ty=Tween(0, .24, MOVE), sx=Tween(1, .24, MOVE), sy=Tween(1, .24, MOVE),
            top=Tween(0, .3, LID), rot=Tween(0, .3, EASE), bot=Tween(0, .3, LID),
        ) for _ in range(2)]
        rw, rh, rr = V["rest"]
        self.mouth = dict(w=Tween(rw, .07, EASE_OUT), h=Tween(rh, .07, EASE_OUT),
                          rad=Tween(rr, .07, EASE_OUT), op=Tween(0.0, .2, EASE))
        self.tag_font = _font("SpaceGrotesk-Bold.ttf", 26)
        self.name_img = spaced_text(_font("SpaceGrotesk-Medium.ttf", 13), "MICKEY", NAME_COLOR, 8)
        self._tag_cache: dict = {}
        self._apply(now)

    # ---- control -------------------------------------------------------
    def set_mood(self, name: str, now: float) -> bool:
        """Change mood; returns False for an unknown name."""
        name = ALIASES.get(name, name)
        if name not in M:
            return False
        self.mood = name
        self._row, self._row_t0 = M[name].get("row"), now
        self.move(0, 0, now)
        return True

    def move(self, x, y, now):
        self.gx, self.gy = x, y
        self.squash, self._unsquash_at = True, now + .15
        self._apply(now)

    def talk(self, now):
        """Mouth moves on its own until quiet() (the 'talk' protocol line)."""
        self.talking, self._vis_next = True, now

    def quiet(self, now):
        self.talking, self._seq, self.vis = False, [], None
        self._apply(now)

    def speak(self, text, now):
        """Mouth shapes for a given text, like the HTML's Speak button."""
        self._seq = [viseme_for(c) for c in text.lower()]
        self._vis_next, self._vis_count = now, 0

    @property
    def color(self):
        return hex_rgb(M[self.mood].get("color", BASE))

    # ---- time ----------------------------------------------------------
    def update(self, now):
        if self._unsquash_at is not None and now >= self._unsquash_at:
            self.squash, self._unsquash_at = False, None
            self._apply(now)
        if now >= self._next_wander:
            while self._next_wander <= now:
                self._next_wander += 1.9
            if self.mood == "idle" and self.vis is None and not self._seq and not self.talking:
                self.move(*self.rng.choice(WANDER), now)
        if (self._seq or self.talking) and now >= self._vis_next:
            v, ms = self._seq.pop(0) if self._seq else viseme_for(self.rng.choice(TALK_TEXT))
            self._vis_count += 1
            self.vis = v
            if self._vis_count % 9 == 0:
                self.move(round((self.rng.random() - .5) * 30), round((self.rng.random() - .5) * 14), now)
            self._apply(now)
            self._vis_next = now + ms / 1000
        elif self.vis is not None and not self._seq and not self.talking and now >= self._vis_next:
            self.vis = None
            self._apply(now)

    def _apply(self, now):
        m = M[self.mood]
        color = hex_rgb(m.get("color", BASE))
        for i, e in enumerate(self.eyes):
            p = {**D, **m, **(m.get("right" if i else "left") or {})}
            sx, sy = (1.16, .86) if self.squash else (1, 1)
            for k, v in (("w", p["w"]), ("h", p["h"]), ("r", p["r"]), ("col", color),
                         ("tx", self.gx), ("ty", self.gy + p["dy"]), ("sx", sx), ("sy", sy),
                         ("top", p["top"]), ("rot", p["rot"] * (-1 if i else 1)), ("bot", p["bot"])):
                e[k].set(v, now)
            self.heart[i] = bool(p.get("heart"))
        w, h, rad = V[self.vis or "rest"]
        self.mouth["w"].set(w, now); self.mouth["h"].set(h, now); self.mouth["rad"].set(rad, now)
        self.mouth["op"].set(1.0 if self.vis else 0.0, now)

    # ---- drawing -------------------------------------------------------
    def _eye(self, w, h, r, top, rot, bot, heart, color):
        """The eye with its lids. As in the HTML the lids are black *inside* the
        eye shape, so the glow still traces the whole eye."""
        ss = self.ss
        size = (max(1, round(w * ss)), max(1, round(h * ss)))
        shape = ([(x * ss, y * ss) for x, y in HEART] if heart
                 else rrect_points(0, 0, w * ss, h * ss, (r * ss,) * 8))
        out = pygame.Surface(size, pygame.SRCALPHA)
        out.fill((0, 0, 0, 0))
        pygame.draw.polygon(out, (0, 0, 0, 255), shape)       # whole eye, black
        s = pygame.Surface(size, pygame.SRCALPHA)
        s.fill((*color, 0))
        pygame.draw.polygon(s, (*color, 255), shape)          # lit part, lids cut out below
        clear = (*color, 0)
        if top > .5:  # top lid: rotated about its bottom centre
            cx, cy = w / 2, -2 + top
            c, sn = math.cos(math.radians(rot)), math.sin(math.radians(rot))
            pts = [(-.25 * w, -2), (1.25 * w, -2), (1.25 * w, cy), (-.25 * w, cy)]
            pygame.draw.polygon(s, clear, [((cx + (x - cx) * c - (y - cy) * sn) * ss,
                                            (cy + (x - cx) * sn + (y - cy) * c) * ss) for x, y in pts])
        if bot > .5:  # bottom lid: half-ellipse top, pushed 30% below the eye
            x0, lw, yt = -.2 * w * ss, 1.4 * w * ss, (h - .7 * bot) * ss
            pygame.draw.ellipse(s, clear, pygame.Rect(round(x0), round(yt), round(lw), max(1, round(bot * ss))))
            pygame.draw.rect(s, clear, pygame.Rect(round(x0), round(yt + bot * ss / 2), round(lw), round(bot * ss / 2) + 2))
        out.blit(s, (0, 0))
        return out

    def _mouth(self, w, h, rad, color):
        ss = self.ss
        s = pygame.Surface((max(1, round(w * ss)), max(1, round(h * ss))), pygame.SRCALPHA)
        s.fill((*color, 0))
        dark = tuple(round(c * .65) for c in color)  # inset 6px rgba(0,0,0,.35)
        pygame.draw.polygon(s, (*dark, 255), rrect_points(0, 0, w * ss, h * ss, [r * ss for r in rad]))
        inset = 6
        if w > 2 * inset and h > 2 * inset:
            pygame.draw.polygon(s, (*color, 255), rrect_points(
                inset * ss, inset * ss, (w - 2 * inset) * ss, (h - 2 * inset) * ss, [max(0, r - inset) * ss for r in rad]))
        return pygame.transform.smoothscale(s, (max(1, round(w)), max(1, round(h))))

    def draw(self, screen: pygame.Surface, now: float):
        screen.fill(BG)
        t = now - self._row_t0
        rdx = keyframes(t, .5, SHAKE, iterations=3) if self._row == "shake" else 0
        rdy = keyframes(t, .32, LAUGH) if self._row == "laugh" else 0
        rs = keyframes(t, 1.1, BEAT) if self._row == "beat" else 1
        blink = keyframes(now - self.t0, 4.6, BLINK, ease=EASE)

        eyes = []
        for i, e in enumerate(self.eyes):
            g = {k: tw.get(now) for k, tw in e.items()}
            col = tuple(max(0, min(255, round(c))) for c in g["col"])
            img = self._eye(g["w"], g["h"], g["r"], g["top"], g["rot"], g["bot"], self.heart[i], col)
            size = (max(1, round(g["w"] * g["sx"] * rs)), max(1, round(g["h"] * g["sy"] * blink * rs)))
            img = pygame.transform.smoothscale(img, size)
            cx = ROW_X + (SLOT_X[i] + g["tx"] - ROW_X) * rs + rdx
            cy = ROW_Y + g["ty"] * blink * rs + rdy
            eyes.append((img, (round(cx), round(cy)), col))
        if self.show_glow:  # drop-shadow(0 0 22px color55)
            for img, c, col in eyes:
                halo = glow(img, col, 22, 0x55)
                screen.blit(halo, halo.get_rect(center=c))
        for img, c, _ in eyes:
            screen.blit(img, img.get_rect(center=c))

        op = self.mouth["op"].get(now)
        if op > .01:
            color = self.color
            img = self._mouth(self.mouth["w"].get(now), self.mouth["h"].get(now), self.mouth["rad"].get(now), color)
            if self.show_glow:  # box-shadow 0 0 16px color88
                halo = glow(img, color, 16, round(0x88 * op))
                screen.blit(halo, halo.get_rect(center=MOUTH_C))
            img.set_alpha(round(255 * op))
            screen.blit(img, img.get_rect(center=MOUTH_C))

        tag = M[self.mood].get("tag")
        if tag:
            key = (tag, self.color)
            if key not in self._tag_cache:
                self._tag_cache[key] = spaced_text(self.tag_font, tag, self.color, 4)
            img = self._tag_cache[key]
            k = keyframes(t, 2.0, FLOAT)
            img.set_alpha(round(255 * (1 - .3 * k)))
            screen.blit(img, img.get_rect(midtop=(W // 2, round(36 - 8 * k))))
        screen.blit(self.name_img, self.name_img.get_rect(midbottom=(W // 2, H - 22)))
