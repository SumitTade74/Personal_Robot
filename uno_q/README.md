# UNO Q microcontroller side

Sketches for the STM32 side of the Arduino UNO Q, driving the Waveshare 3.2" TFT
Touch Shield (ILI9341 320x240 + XPT2046 resistive touch) plugged onto the board.

| Folder | What it is |
|---|---|
| `libraries/MickeyTouch` | Touch reading that works on the UNO Q: calibrated, filtered, sensitive |
| `touch_calibrate` | Draw test; hold the screen while it starts to calibrate (5 points) |
| `screen_test` | First colour/eyes test (uses the old touch library, which doesn't work here) |
| `touch_probe` | Last diagnostic probe (hardware SPI register check) |

## Shield setup

- **SPI Config switch → `D11/D12/D13`** (not ICSP: the UNO Q's ICSP-position header is a different SPI bus).
- Pins: LCD CS D10, DC D7, RST D8, backlight D9 · touch CS D4, IRQ D3, BUSY D6 · SD CS D5.

## Why MickeyTouch and not XPT2046_Touchscreen

On the UNO Q's Arduino core (arduino:zephyr 1.1.0) the hardware SPI **writes** fine
(the LCD works) but **reads** on MISO (D12, PB14) return garbage, even though the pin
is correctly set to SPI2 MISO (AF5). The touch library then reports a firm press at
random places. Reading the same pin by hand works, so MickeyTouch switches
D13/D11/D12 to plain GPIO for each touch reading (under 1 ms) and back again.

Measured on this shield: pressure untouched 0-26, light touch 35-222, normal ~1650;
threshold `zMin = 60`. Calibration: 5-point least-squares affine fit, worst point 5.8 px.

## Build and upload (from the Mac)

App Lab installs `arduino-cli` and the UNO Q core. With the board on USB:

```bash
CLI=~/Library/Application\ Support/arduino_applab_workspace/resources/arduino/arduino-cli/arduino-cli
$CLI lib install "Adafruit ILI9341" "Adafruit GFX Library" "Arduino_RouterBridge"
$CLI compile -b arduino:zephyr:unoq --libraries uno_q/libraries uno_q/touch_calibrate
$CLI upload  -b arduino:zephyr:unoq -p /dev/cu.usbmodem<...> uno_q/touch_calibrate
```

`Monitor.println(...)` output from a sketch appears on the Mac's `/dev/cu.usbmodem...` serial port.

## mickey_app: the face + the learner (App Lab app)

- `sketch/` draws Mickey's face on the shield (~24 fps) and reports touches: a short tap, or a hold of ~1 s.
- `python/` runs on Linux: something happens (greet / poke / bored), `brain.py` picks a mood, the face shows it.
  Tap within 5 s = like, hold = no. Learning is saved in `data/brain.json` inside the app folder (counts only).
- The board's clock is UTC; set `MICKEY_TZ` if your time zone is not the default in `main.py`.

Copy to the board and start (no rsync on the board):

    cd uno_q/mickey_app
    tar cf - --exclude data --exclude __pycache__ . | ssh arduino@shakespeare.local 'mkdir -p ArduinoApps/mickey && tar xf - -C ArduinoApps/mickey'
    ssh arduino@shakespeare.local 'arduino-app-cli app start user:mickey'

`python/brain.py` is a copy of the repo's `brain.py`; keep them the same.

Set it to start at power-on: `ssh arduino@shakespeare.local 'arduino-app-cli properties set default user:mickey'`.

**Voice (Mac):** the app listens on port 8770 for the Mac's voice client (`mac-assistant`'s `mickey.sh`), which sends
moods and "talking" and gets your taps back. It needs the token from `data/link_token`, created on first start.
Copy it without printing it:

    ssh arduino@shakespeare.local 'cat ~/ArduinoApps/mickey/data/link_token' > ~/.config/mac-assistant/mickey_link_token
    chmod 600 ~/.config/mac-assistant/mickey_link_token

While the Mac is chatting, Mickey's own reactions (and the lesson) pause for 20 s.

`bench/` is the pixel-push speed test: the Zephyr SPI driver manages ~3 Mbit/s; writing the SPI2 registers directly
sends a full frame in 32.5 ms (40 MHz).
