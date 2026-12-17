"""Check that Mickey's learner works, with a pretend user instead of you.

The pretend user has secret tastes (below). We let Mickey learn for N answers
and compare how often the user liked its reactions against picking at random.

    python simulate.py            # 600 interactions
    python simulate.py -n 2000 --seed 3
"""

from __future__ import annotations

import argparse
import random

from brain import ACTIONS, EVENTS, TIMES, Brain

BASE_LIKE = 0.12   # chance of liking a reaction that isn't one of its favourites
RESPOND = 0.7      # how often the user bothers to answer at all
TASTES = {
    "greet": {"morning": {"happy": .9, "surprised": .5}, "afternoon": {"happy": .8, "love": .6},
              "evening": {"love": .9, "happy": .6}, "night": {"sleepy": .9, "love": .4}},
    "poke": {t: {"laugh": .9, "surprised": .6, "angry": .02} for t in TIMES},
    "bored": {t: {"confused": .7, "sleepy": .5} for t in TIMES},
}


def like_chance(event, tb, action):
    return TASTES[event][tb].get(action, BASE_LIKE)


def run(policy, n, rng):
    """Returns the like rate in blocks of n/10 interactions."""
    likes, answered, blocks = 0, 0, []
    for i in range(1, n + 1):
        event, tb = rng.choice(EVENTS), rng.choice(TIMES)
        action = policy.choose(event, tb)
        reward = 0
        if rng.random() < RESPOND:
            reward = 1 if rng.random() < like_chance(event, tb, action) else -1
            likes += reward > 0; answered += 1
        if hasattr(policy, "feedback"):
            policy.feedback(event, tb, action, reward)
        if i % (n // 10) == 0:
            blocks.append(likes / max(1, answered)); likes = answered = 0
    return blocks


class Random:
    def __init__(self, rng): self.rng = rng
    def choose(self, event, tb): return self.rng.choice(ACTIONS)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-n", type=int, default=600)
    ap.add_argument("--seed", type=int, default=1)
    a = ap.parse_args()

    brain = Brain(path=None, rng=random.Random(a.seed))
    learned = run(brain, a.n, random.Random(a.seed + 100))
    baseline = run(Random(random.Random(a.seed)), a.n, random.Random(a.seed + 100))

    step = a.n // 10
    print(f"Liked reactions per {step} interactions (Mickey vs random):")
    for i, (m, r) in enumerate(zip(learned, baseline), 1):
        print(f"  {i * step:5d}  Mickey {m:4.0%} {'#' * round(m * 30):30s}  random {r:4.0%}")

    right = 0
    print("\nWhat Mickey thinks you like best (true favourite in brackets):")
    for e in EVENTS:
        for t in TIMES:
            top = brain.ranking(e, t)[0][0]
            best = max(ACTIONS, key=lambda x: like_chance(e, t, x))
            right += top == best
            print(f"  {e:5s} {t:9s} {top:9s} ({best}){'' if top == best else '  <- not yet'}")
    print(f"\nGot {right} of {len(EVENTS) * len(TIMES)} favourites right after {a.n} interactions.")


if __name__ == "__main__":
    main()
