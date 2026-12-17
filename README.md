# Mickey on the Arduino UNO Q

Mickey's face, his reaction sounds, and his first lesson: **learning which reactions you like**.
Everything runs on the UNO Q's Linux side, offline. No sensors needed yet.

| File | What it is |
|---|---|
| `mickey.py` | The app: face full screen, sounds, learning |
| `face.py` | The "Squishy" face, ported from `Mickey-squishy.html` to pygame |
| `brain.py` | The learner (contextual bandit, Thompson sampling) |
| `sounds.py` | Mood chirps, from `mac-assistant/mickey_sounds.py` |
| `simulate.py` | Checks the learner with a pretend user |
| `preview.py` | Saves every mood as a PNG in `preview/` and times the drawing |
| `HANDOFF.md` | Notes carried over from the ESP32 version |

## How Mickey learns

| | |
|---|---|
| **Situation** | `greet` (you come back after 5 min, or he just started) · `poke` (you click him) · `bored` (3 quiet minutes) + time of day |
| **Action** | a mood: happy, laugh, sad, angry, surprised, confused, sleepy, love |
| **Reward** | within 5 s: **click / Space** = like · **right-click / Down** = no · nothing = not counted |

He keeps a score per situation and mood, still tries less-known moods now and then,
and shows your favourites more and more. Press **L** to see what he has learned.
The pretend-user test goes from about 30% liked reactions (random) to about 70% after
600 answers, and finds about 11 of 12 favourites (average of 20 runs).

Saved in `~/.local/share/mickey/brain.json`: counts only, no audio. Delete it to start over.

## Keys

`1`–`9` show a mood · `S` speak demo · `T` mouth talking on/off · `L` learned ·
`G` / `P` / `B` try greet / poke / bored · `F` full screen · `Esc` quit

## Run on the Mac (to try it)

```bash
uv venv ~/.venvs/mickey && uv pip install -p ~/.venvs/mickey pygame numpy
~/.venvs/mickey/bin/python mickey.py --windowed --show-fps
```

## Run on the UNO Q

The board needs a monitor, keyboard and mouse on a **powered** USB-C hub.

1. Copy the folder to the board, from the Mac:
   ```bash
   rsync -av --exclude preview --exclude __pycache__ ./ arduino@<board-name>.local:~/mickey/
   ```
2. On the board (its desktop terminal, or SSH):
   ```bash
   sudo apt update && sudo apt install -y python3-pygame python3-numpy
   ```
3. Start it **on the board's desktop** (open a terminal there):
   ```bash
   cd ~/mickey && python3 mickey.py --show-fps
   ```
   From SSH instead, try `DISPLAY=:0 python3 mickey.py`.

If it runs below about 25 fps (2 GB board), use the speed options:
`--ss 1` (less smooth edges), then `--no-glow`, or `--fps 24`.

Not tested on the board yet: the pygame packages, how the display is reached over SSH,
and the speed.

## Next steps

- **Touch sensor** on the MCU → a real "pat" replaces the mouse click (Bridge: `Bridge.call`).
- The LED matrix shows a small icon for the current mood.
- **Distance sensor / camera** → he knows when you're really there (better `greet`).
- **Mic + speaker** → connect to `robot_server.py` on the Mac for talking (`talk` / `quiet`).
