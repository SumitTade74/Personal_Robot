# Mickey on the Arduino UNO Q (RL) – handoff from the ESP32 version

Source project: ~/Documents/My_Projects/mac-assistant (robot_server.py, robot_client.py,
mickey_sounds.py, robot_firmware/, robot_enclosure/). Face design source: the user's
Mickey-squishy.html. The ESP32 version stays as is.

## Face (port exactly, don't redesign)
- Two rounded-rect eyes #f2f5f7 on dark, soft glow. Mood shapes {w,h,r,top-lid,rot,bottom-lid,dy} from the HTML.
- Moods: idle, happy, laugh, sad, angry, surprised, confused, sleepy, love (pink #ff6fa5, heart eyes).
  Tags: laugh "HA HA", confused "?", sleepy "z z". Row anims: laugh, shake, beat.
- Tweens: size (.3,1.6,.5,1) 280 ms; move (.3,1.7,.5,1) 240 ms; lids (.3,1.4,.5,1) 300 ms.
- Life: squash (1.16,0.86) 150 ms per move, wander every 1.9 s, blink every 4.6 s.
- Mouth only while talking: visemes ease 70 ms, fade 200 ms. "MICKEY" name text.
- Protocol (text lines): mood names in (neutral→idle, thinking→confused); talk/quiet;
  face replies "mood: X" on change, client plays the sound.

## Sounds (mickey_sounds.py, 16 kHz, vol 0.3)
happy rising chirp · laugh he-he-he · sad falling whine · angry buzzy grumble · surprised whoop ·
confused wobbly hmm? · sleepy yawn+snore · love two notes+sparkle · idle boop. listening/thinking silent.

## UNO Q
- Linux side (QRB2210, 4x A53, Debian, 2/4 GB): Python, face, RL, audio, networking.
- MCU side (STM32U585): motors, servos, sensors, safety timeouts. 8x13 LED matrix.
- Bridge RPC: sketch `Bridge.provide("set_servo", setServo);` ↔ Python `Bridge.call("set_servo", 90)`.
- Start: Arduino App Lab on the Mac → setup Wi-Fi → `ssh arduino@<board>.local`.

## Architecture
UNO Q Linux: face renderer (pygame/HTML) · RL agent · mic/speaker + "Hey Mickey" · client of robot_server.py (port 8765, token)
MCU: motors/servos · sensors (distance, IMU, touch) · stop on timeout
LLM stays on the Mac (Ollama qwen3:8b) or later DGX Spark.
RL: simulate first (Gymnasium + tabular Q / DQN / PPO), then short safe episodes on the robot.
Ideas: turn to face you · approach without bumping · learn which reactions you like (tap = reward).

## To do carried over
- "Hey Mickey" wake word: generalise train_wake.py, synthetic + ~30 own recordings, hey mac / hey mickey as mutual negatives.

## Rules
- Listen only after the wake word; no logging of other speech unless ASSISTANT_DEBUG=1.
- No personal details in public repos. Wake models/recordings stay in ~/.config/mac-assistant.
- Secrets in Keychain / secret store only. Mickey gets no computer-control tools; server needs a token.
- Camera only on request; delete captures. Original design only, no Disney look.
- Ask before committing or pushing. Keep replies short.

## Open questions
UNO Q 2 GB or 4 GB, owned? · Screen: USB-C display or Waveshare shield on the MCU? ·
Motors/sensors, and what to learn first? · Same repo (new folder) or new repo?
