"""Mickey's first lesson: which reaction do you like, in which situation?

This is the simplest kind of reinforcement learning, a *contextual bandit*:
  state  = what just happened (greet / poke / bored) + time of day
  action = the mood Mickey shows (happy, laugh, love, ...)
  reward = you click (+1, like) or right-click (-1, no); no answer teaches nothing

Mickey picks actions with Thompson sampling: for every mood it keeps a
Beta(1 + likes, 1 + dislikes) belief, draws a guess from each and shows the best
guess. Moods it knows little about get wild guesses, so it keeps trying them now
and then (exploration); moods you clearly like win more and more (exploitation).
What it learns at one time of day partly carries over to the others (SHARE).

Saved to ~/.local/share/mickey/brain.json (or $MICKEY_DATA). No audio or speech
is stored, only counts and a short history of choices.
"""

from __future__ import annotations

import json
import os
import random
import time
from pathlib import Path

EVENTS = ("greet", "poke", "bored")
TIMES = ("morning", "afternoon", "evening", "night")
ACTIONS = ("happy", "laugh", "sad", "angry", "surprised", "confused", "sleepy", "love")
SHARE = 0.3        # weight of the same event's answers at other times of day
HISTORY_MAX = 2000
LIKE, NO, IGNORED = 0, 1, 2


def time_bucket(hour: int | None = None) -> str:
    h = time.localtime().tm_hour if hour is None else hour
    if 5 <= h < 12: return "morning"
    if 12 <= h < 17: return "afternoon"
    if 17 <= h < 22: return "evening"
    return "night"


def default_path() -> Path:
    return Path(os.environ.get("MICKEY_DATA", Path.home() / ".local" / "share" / "mickey")) / "brain.json"


class Brain:
    def __init__(self, path: Path | None = None, rng: random.Random | None = None):
        self.path, self.rng = path, rng or random.Random()
        self.stats = {e: {t: {a: [0, 0, 0] for a in ACTIONS} for t in TIMES} for e in EVENTS}
        self.history: list[dict] = []
        if path and path.exists():
            data = json.loads(path.read_text())
            for e, by_t in data.get("stats", {}).items():
                for t, by_a in by_t.items():
                    for a, c in by_a.items():
                        if e in EVENTS and t in TIMES and a in ACTIONS:
                            self.stats[e][t][a] = list(c)[:3]
            self.history = data.get("history", [])[-HISTORY_MAX:]

    def _evidence(self, event, tb, action):
        here = self.stats[event][tb][action]
        likes = sum(self.stats[event][t][action][LIKE] for t in TIMES)
        nos = sum(self.stats[event][t][action][NO] for t in TIMES)
        return here[LIKE] + SHARE * (likes - here[LIKE]), here[NO] + SHARE * (nos - here[NO])

    def choose(self, event: str, tb: str | None = None) -> str:
        tb = tb or time_bucket()
        draws = {a: self.rng.betavariate(1 + l, 1 + n) for a in ACTIONS for l, n in [self._evidence(event, tb, a)]}
        return max(draws, key=draws.get)

    def feedback(self, event: str, tb: str, action: str, reward: int):
        """reward: +1 like, -1 no, 0 no answer."""
        i = LIKE if reward > 0 else NO if reward < 0 else IGNORED
        self.stats[event][tb][action][i] += 1
        self.history.append(dict(t=round(time.time()), event=event, time=tb, action=action, reward=reward))
        del self.history[:-HISTORY_MAX]
        self.save()

    def ranking(self, event: str, tb: str) -> list[tuple[str, float, int, int]]:
        """Moods from most to least liked: (mood, chance you like it, likes, nos)."""
        rows = []
        for a in ACTIONS:
            l, n = self._evidence(event, tb, a)
            here = self.stats[event][tb][a]
            rows.append((a, (1 + l) / (2 + l + n), here[LIKE], here[NO]))
        return sorted(rows, key=lambda r: -r[1])

    @property
    def answers(self) -> int:
        return sum(c[LIKE] + c[NO] for by_t in self.stats.values() for by_a in by_t.values() for c in by_a.values())

    def save(self):
        if not self.path:
            return
        self.path.parent.mkdir(parents=True, exist_ok=True)
        tmp = self.path.with_suffix(".tmp")
        tmp.write_text(json.dumps(dict(version=1, stats=self.stats, history=self.history)))
        tmp.replace(self.path)
