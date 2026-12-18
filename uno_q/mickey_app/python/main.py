# Mickey on the UNO Q, Linux side: decides how Mickey reacts and learns from your taps.
#
#   something happens (greet / poke / bored) -> brain picks a mood -> face shows it
#   tap the screen within 5 s  = "I like that"   (+1)
#   hold the screen ~1 s       = "no, not that"  (-1)
#   no answer                  = counted as ignored (teaches nothing)
#
# The face itself is drawn by the sketch; we only send it mood names.
#
# Wi-Fi link (port 8770): the Mac (voice, LLM, camera) connects, sends the token from
# data/link_token, then one JSON object per line: {"face": "happy"} / {"face": "talk"} ...
# We send back {"event": "touch", "value": "tap"|"hold"} and {"event": "mood", "value": ...}
# when Mickey reacts by himself (so the Mac can play his chirp). While the Mac is chatting,
# Mickey's own reactions pause.
# Only counts and a short history of choices are stored (data/brain.json), nothing else.
import hmac
import json
import os
import secrets
import socket
import threading
import time
from pathlib import Path

# the board's clock runs on UTC; morning/evening should follow your own day
os.environ["TZ"] = os.environ.get("MICKEY_TZ", "Europe/Berlin")
time.tzset()

from arduino.app_utils import App, Bridge
from brain import Brain, time_bucket

FEEDBACK_S = 5.0        # time to answer after a reaction
HOLD_S = 6.0            # how long a reaction stays before Mickey relaxes
BORED_AFTER_S = 180.0   # quiet this long -> Mickey gets bored (once)
AWAY_S = 300.0          # quiet this long -> next tap is a greeting
CHAT_QUIET_S = 20.0     # after the Mac's last face command, Mickey's own reactions wait this long
LINK_PORT = 8770

DATA = Path(os.environ.get("MICKEY_DATA", Path(__file__).resolve().parent.parent / "data"))
brain = Brain(DATA / "brain.json")
lock = threading.Lock()
state = dict(pending=None, idle_at=0.0, last_activity=time.time(), bored_done=False, greeted=False, chat_until=0.0)
started = time.time()


def link_token() -> str:
    path = DATA / "link_token"
    if not path.exists():
        DATA.mkdir(parents=True, exist_ok=True)
        path.write_text(secrets.token_urlsafe(24))
        path.chmod(0o600)
    return path.read_text().strip()


TOKEN = link_token()
mac = None                  # the connected Mac (a socket), if any
mac_lock = threading.Lock()


def to_mac(event: str, value: str):
    global mac
    with mac_lock:
        if mac:
            try:
                mac.sendall((json.dumps({"event": event, "value": value}) + "\n").encode())
            except OSError:
                mac = None


def serve_mac(conn: socket.socket, addr):
    global mac
    conn.settimeout(10)
    f = conn.makefile("r", encoding="utf-8", newline="\n")
    try:
        hello = json.loads(f.readline() or "{}")
        if not hmac.compare_digest(str(hello.get("token", "")), TOKEN):
            conn.sendall(b'{"error": "bad token"}\n')
            print(f"link: refused {addr[0]} (bad token)")
            return
        conn.sendall(b'{"ok": "mickey"}\n')
        conn.settimeout(None)
        with mac_lock:
            if mac:
                mac.close()    # the newest Mac connection wins
            mac = conn
        print(f"link: Mac connected from {addr[0]}")
        for line in f:
            msg = json.loads(line)
            cmd = str(msg.get("face", ""))[:20]
            if cmd:
                with lock:
                    state["chat_until"] = time.time() + CHAT_QUIET_S
                    state["last_activity"], state["bored_done"] = time.time(), False
                    if state["pending"]:   # a chat interrupts the lesson: no answer, nothing learned
                        state["pending"] = None
                    state["idle_at"] = 0.0
                face(cmd)
    except (OSError, ValueError) as e:
        print(f"link: {addr[0]} {e}")
    finally:
        with mac_lock:
            if mac is conn:
                mac = None
                print("link: Mac disconnected")
        conn.close()


def listen_for_mac():
    srv = socket.create_server(("0.0.0.0", LINK_PORT))
    while True:
        conn, addr = srv.accept()
        threading.Thread(target=serve_mac, args=(conn, addr), daemon=True).start()


threading.Thread(target=listen_for_mac, daemon=True).start()


def face(cmd: str):
    try:
        Bridge.call("face", cmd)
    except Exception as e:  # the sketch may still be starting
        print(f"face {cmd}: {e}")


def react(event: str):
    """Pick a mood for this event and show it. Call with the lock held."""
    tb = time_bucket()
    action = brain.choose(event, tb)
    now = time.time()
    state.update(pending=(event, tb, action, now + FEEDBACK_S), idle_at=now + HOLD_S)
    face(action)
    to_mac("mood", action)
    print(f"{event} ({tb}) -> {action}")


def answer(reward: int):
    event, tb, action, _ = state["pending"]
    brain.feedback(event, tb, action, reward)
    state["pending"] = None
    word = {1: "liked", -1: "not liked", 0: "no answer"}[reward]
    print(f"  {action}: {word}  (learned from {brain.answers} answers)")


def on_touch(kind: str):
    to_mac("touch", kind)
    with lock:
        now = time.time()
        if now < state["chat_until"]:      # chatting: the Mac decides what a tap means
            state["last_activity"] = now
            return
        away = now - state["last_activity"] >= AWAY_S
        state["last_activity"], state["bored_done"] = now, False
        if state["pending"]:
            if kind == "tap":
                answer(+1)
                state["idle_at"] = now + 2.0   # enjoy it a moment, then relax
            else:
                answer(-1)
                face("idle")
                state["idle_at"] = 0.0
        elif kind == "tap":
            react("greet" if away else "poke")


Bridge.provide("touch", on_touch)


def loop():
    time.sleep(0.2)
    with lock:
        now = time.time()
        if now < state["chat_until"]:
            return
        if not state["greeted"] and now - started > 3:
            state["greeted"] = True
            react("greet")
        p = state["pending"]
        if p and now > p[3]:
            answer(0)
        if state["idle_at"] and now > state["idle_at"] and not state["pending"]:
            state["idle_at"] = 0.0
            face("idle")
        if not state["pending"] and not state["bored_done"] and now - state["last_activity"] > BORED_AFTER_S:
            state["bored_done"] = True
            react("bored")


print(f"Mickey learner: {brain.answers} answers so far, local time {time.strftime('%H:%M %Z')} ({time_bucket()}), saving to {DATA}")
App.run(user_loop=loop)
