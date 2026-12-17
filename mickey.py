#!/usr/bin/env python3
"""Mickey on the Arduino UNO Q: his face, his sounds, and his first lesson.

Mickey reacts to things with a mood and learns which reactions you like:
  greet  you come back after a while (mouse/keyboard), or he just started
  poke   you click on him
  bored  nobody touched anything for a few minutes
After a reaction you have 5 s to answer:
  click / Space / Up = like      right-click / Down / Backspace = no

Keys: 1-9 show a mood · S speak demo · T talk on/off · L what he learned
      G/P/B try greet/poke/bored · F fullscreen · Esc quit
"""

from __future__ import annotations

import argparse
import time

import numpy as np
import pygame

import sounds
from brain import EVENTS, Brain, default_path, time_bucket
from face import MOODS, NAME_COLOR, W, H, Face

FEEDBACK_S = 5.0   # time to answer after a reaction
HOLD_S = 6.0       # then back to idle
HINT_UNTIL = 15    # show the "click = like" hint until this many answers


class Mickey:
    def __init__(self, a):
        self.a = a
        pygame.mixer.pre_init(sounds.RATE, -16, 1, 512)
        pygame.init()
        flags = pygame.SCALED | (0 if a.windowed else pygame.FULLSCREEN)
        try:
            self.screen = pygame.display.set_mode((W, H), flags, vsync=1)
        except pygame.error:
            self.screen = pygame.display.set_mode((W, H), flags)
        pygame.display.set_caption("Mickey")
        pygame.mouse.set_visible(a.windowed)
        now = time.monotonic()
        self.face = Face(now, ss=a.ss, show_glow=not a.no_glow)
        self.brain = Brain(default_path())
        self.small = pygame.font.Font(None, 22)
        self.sfx = self._load_sounds()
        self.pending = None            # (event, time bucket, action, answer deadline)
        self.idle_at = None            # when to go back to idle
        self.last_activity = now
        self.last_reaction = now
        self.bored_done = False
        self.greet_at = now + 2.0      # say hello after starting
        self.overlay = False
        self.ack = None                # ("+" or "-", until)

    def _load_sounds(self):
        if self.a.mute or not pygame.mixer.get_init():
            return {}
        rate, _, ch = pygame.mixer.get_init()
        out = {}
        for m in MOODS:
            y = np.frombuffer(sounds.sound(m), "<i2").astype(np.float32)
            if rate != sounds.RATE:  # device refused 16 kHz: resample
                y = np.interp(np.arange(0, len(y), sounds.RATE / rate), np.arange(len(y)), y)
            y = np.repeat(y[:, None], ch, axis=1) if ch > 1 else y
            out[m] = pygame.mixer.Sound(buffer=y.astype("<i2").tobytes())
        return out

    # ---- what Mickey does --------------------------------------------
    def show(self, mood, now, hold=True):
        self.face.set_mood(mood, now)
        if mood in self.sfx:
            self.sfx[mood].play()
        self.idle_at = now + HOLD_S if hold else None

    def react(self, event, now):
        if self.pending:
            return
        tb = time_bucket()
        action = self.brain.choose(event, tb)
        self.show(action, now)
        self.pending = (event, tb, action, now + FEEDBACK_S)
        self.last_reaction = now

    def answer(self, reward, now):
        if not self.pending:
            return False
        event, tb, action, _ = self.pending
        self.brain.feedback(event, tb, action, reward)
        self.pending = None
        self.ack = ("+" if reward > 0 else "-", now + 0.9)
        if reward > 0:
            self.face.move(self.face.gx, self.face.gy, now)  # happy little squish
        else:
            self.face.set_mood("idle", now); self.idle_at = None
        return True

    def activity(self, now) -> bool:
        """Someone touched the mouse or keyboard. True if that was a greeting."""
        away = now - self.last_activity
        self.last_activity, self.bored_done = now, False
        if away >= self.a.away_min * 60 and not self.pending:
            self.react("greet", now)
            return True
        return False

    # ---- loop ----------------------------------------------------------
    def handle(self, ev, now):
        if ev.type == pygame.QUIT:
            return False
        if ev.type == pygame.MOUSEMOTION:
            self.activity(now)
        elif ev.type == pygame.MOUSEBUTTONDOWN and ev.button in (1, 3):
            if self.activity(now):
                return True
            if ev.button == 1 and not self.answer(+1, now):
                self.react("poke", now)
            elif ev.button == 3:
                self.answer(-1, now)
        elif ev.type == pygame.KEYDOWN:
            if self.activity(now):
                return True
            k = ev.key
            if k in (pygame.K_ESCAPE, pygame.K_q):
                return False
            if pygame.K_1 <= k <= pygame.K_9:
                self.pending = None
                self.show(MOODS[k - pygame.K_1], now, hold=False)
            elif k in (pygame.K_SPACE, pygame.K_UP, pygame.K_RETURN):
                self.answer(+1, now)
            elif k in (pygame.K_DOWN, pygame.K_BACKSPACE):
                self.answer(-1, now)
            elif k == pygame.K_s:
                self.face.speak("Hi! I'm Mickey. Nice to meet you!", now)
            elif k == pygame.K_t:
                (self.face.quiet if self.face.talking else self.face.talk)(now)
            elif k == pygame.K_l:
                self.overlay = not self.overlay
            elif k == pygame.K_f:
                pygame.display.toggle_fullscreen()
            elif k in (pygame.K_g, pygame.K_p, pygame.K_b):
                self.react({pygame.K_g: "greet", pygame.K_p: "poke", pygame.K_b: "bored"}[k], now)
        return True

    def tick(self, now):
        if self.greet_at and now >= self.greet_at:
            self.greet_at = None
            self.react("greet", now)
        if self.pending and now >= self.pending[3]:
            self.brain.feedback(*self.pending[:3], 0)  # no answer
            self.pending = None
        if self.idle_at and now >= self.idle_at:
            self.idle_at = None
            self.face.set_mood("idle", now)
        quiet_for = now - max(self.last_activity, self.last_reaction)
        if not self.bored_done and not self.pending and quiet_for >= self.a.bored_min * 60:
            self.bored_done = True
            self.react("bored", now)
        self.face.update(now)

    def draw(self, now, fps):
        self.face.draw(self.screen, now)
        if self.pending and self.brain.answers < HINT_UNTIL:
            self._text("click = like  ·  right-click = no", (14, H - 14), "bottomleft")
        if self.ack and now < self.ack[1]:
            col = self.face.color if self.ack[0] == "+" else NAME_COLOR
            self._text(self.ack[0], (W // 2 + 70, H - 18), "midbottom", col, size=40)
        if self.overlay:
            self._learned()
        if self.a.show_fps:
            self._text(f"{fps:4.1f} fps", (W - 10, 10), "topright")
        pygame.display.flip()

    def _text(self, s, pos, anchor, color=NAME_COLOR, size=None):
        font = self.small if size is None else pygame.font.Font(None, size)
        img = font.render(s, True, color)
        self.screen.blit(img, img.get_rect(**{anchor: pos}))

    def _learned(self):
        tb = time_bucket()
        panel = pygame.Surface((W - 80, 40 + 30 * len(EVENTS)), pygame.SRCALPHA)
        panel.fill((10, 12, 16, 230))
        self.screen.blit(panel, (40, 40))
        self._text(f"Learned from {self.brain.answers} answers  ·  it's {tb} now", (60, 52), "topleft", (213, 220, 232))
        for i, e in enumerate(EVENTS):
            top = "   ".join(f"{a} {p:.0%} ({l}/{l + n})" for a, p, l, n in self.brain.ranking(e, tb)[:3])
            self._text(f"{e:6s} {top}", (60, 84 + 30 * i), "topleft")

    def run(self):
        clock = pygame.time.Clock()
        running = True
        while running:
            now = time.monotonic()
            for ev in pygame.event.get():
                running = self.handle(ev, now) and running
            self.tick(now)
            self.draw(now, clock.get_fps())
            clock.tick(self.a.fps)
        if self.pending:
            self.brain.feedback(*self.pending[:3], 0)
        pygame.quit()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--windowed", action="store_true", help="a window instead of full screen")
    ap.add_argument("--fps", type=int, default=30)
    ap.add_argument("--ss", type=int, default=2, help="eye supersampling for smooth edges (1 = faster)")
    ap.add_argument("--no-glow", action="store_true", help="skip the glow (faster)")
    ap.add_argument("--mute", action="store_true")
    ap.add_argument("--show-fps", action="store_true")
    ap.add_argument("--away-min", type=float, default=5, help="minutes away before a greeting")
    ap.add_argument("--bored-min", type=float, default=3, help="quiet minutes before he gets bored")
    Mickey(ap.parse_args()).run()


if __name__ == "__main__":
    main()
