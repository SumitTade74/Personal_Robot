"""Render every mood to PNG and time the drawing, without a screen.

    python preview.py            # writes preview/*.png and preview/all.png
"""

from __future__ import annotations

import os
import random
import time
from pathlib import Path

os.environ.setdefault("SDL_VIDEODRIVER", "dummy")
import pygame  # noqa: E402

from face import MOODS, W, H, Face  # noqa: E402

OUT = Path(__file__).parent / "preview"


def main():
    pygame.init()
    OUT.mkdir(exist_ok=True)
    screen = pygame.Surface((W, H))
    shots = []
    for mood in MOODS + ["talking"]:
        face = Face(now=0.0, rng=random.Random(1))
        face._next_wander = 1e9  # keep the eyes centred for the picture
        if mood == "talking":
            face.speak("a" * 20, 0.0)  # hold an open "A" for the picture
        else:
            face.set_mood(mood, 0.0)
        t = 0.0
        while t < 1.0:
            t += 1 / 30
            face.update(t)
        face.draw(screen, 1.0)
        pygame.image.save(screen, OUT / f"{mood}.png")
        shots.append(screen.copy())

    cols = 4
    sheet = pygame.Surface((cols * W // 2, -(-len(shots) // cols) * H // 2))
    for i, s in enumerate(shots):
        sheet.blit(pygame.transform.smoothscale(s, (W // 2, H // 2)), ((i % cols) * W // 2, (i // cols) * H // 2))
    pygame.image.save(sheet, OUT / "all.png")

    for ss, glow in ((2, True), (1, True), (1, False)):
        face = Face(now=0.0, ss=ss, show_glow=glow)
        face.talk(0.0)
        n, t0 = 300, time.perf_counter()
        for i in range(n):
            if i % 60 == 0:
                face.set_mood(MOODS[(i // 60) % len(MOODS)], i / 30)
            face.update(i / 30)
            face.draw(screen, i / 30)
        ms = (time.perf_counter() - t0) / n * 1000
        print(f"ss={ss} glow={glow}: {ms:.1f} ms per frame on this machine")
    print(f"pictures in {OUT}")


if __name__ == "__main__":
    main()
