#!/usr/bin/env python3
# Copyright (C) 2026 RadianceX
# SPDX-License-Identifier: 0BSD
"""Hardware test: drives a flashed board over its UART and checks every screen, single player and
co-op against simulated opponents. Screenshots go to the directory given as the first argument.

The last part of the input path (CapSense pads) needs a finger and is not covered.
"""
import os
import sys
import time

from board import Board

OUT = sys.argv[1] if len(sys.argv) > 1 else "."
board = Board()
failures = 0


def check(ok, what):
    global failures
    failures += not ok
    print("PASS" if ok else "FAIL", what, flush=True)


def shot(name):
    board.frame().save(os.path.join(OUT, name + ".png"))


def panel_matches(name):
    """The menus stand still, so the frame buffer and the display's memory must agree."""
    frame, panel = board.frame(), board.panel()
    panel.save(os.path.join(OUT, name + "_panel.png"))
    # The panel keeps 5/6/5 bits per color.
    worst = max(abs(a - b) for a, b in zip(frame.tobytes(), panel.tobytes()))
    check(worst <= 8, f"display memory shows the {name} screen (largest color error {worst})")


def on(screen, timeout=4.0):
    return board.wait(lambda s: s["screen"] == screen, timeout, f"screen {screen}")


def key(slider):
    """One tap on a slider end, as used in menus."""
    board.send(f"SLIDER {slider}")
    time.sleep(0.1)
    board.send("SLIDER OFF")
    time.sleep(0.1)


def leave_match():
    """BTN1 opens the pause menu, its second entry is EXIT."""
    if board.status()["paused"] == "0":
        board.send("BTN1")
    time.sleep(0.6)
    board.send("SLIDER 300")
    time.sleep(0.1)
    board.send("SLIDER OFF")
    time.sleep(0.1)
    board.send("BTN0")


def to_menu():
    for _ in range(4):
        screen = board.status()["screen"]
        if screen == "MENU":
            break
        leave_match() if screen == "GAME" and board.status()["phase"] != "OVER" else board.send("BTN1")
        time.sleep(1.2)
    if board.status()["sel"] != "0":
        key(0)
    return on("MENU")


def ints(text):
    return [int(v) for v in text.replace(",", " ").replace(":", " ").split()]


def pick(name):
    """Move the cursor to a peer and press BTN0."""
    for _ in range(8):
        status = board.status()
        names = [n for n, _ in status["peer_list"]]
        row, cursor = names.index(name), int(status["peer_sel"])
        if row == cursor:
            break
        key(300 if row > cursor else 0)
    board.send("BTN0")
    return on("CONFIRM")


def single_player():
    status = to_menu()
    scans, start = int(status["scans"]), time.monotonic()
    time.sleep(1)
    rate = (int(board.status()["scans"]) - scans) / (time.monotonic() - start)
    check(rate > 30, f"CapSense is scanning ({rate:.0f} scans per second)")
    check(status["sel"] == "0", "menu starts on SINGLE PLAYER")
    panel_matches("menu")
    board.send("BTN0")
    status = on("DIFFICULTY")
    check(status["level"] == "1", "difficulty starts on NORMAL")
    panel_matches("difficulty")
    key(300)
    check(board.status()["level"] == "2", "slider end selects HARD")
    board.send("BTN1")
    on("MENU")
    board.send("BTN0")
    check(on("DIFFICULTY")["level"] == "2", "BTN1 goes back, and the level is remembered")
    key(0)
    check(board.status()["level"] == "1", "slider end selects NORMAL")
    board.send("BTN0")
    status = on("GAME")
    check(status["coop"] == "0", "BTN0 starts a single-player match")

    paddles = []
    for slider in (0, 300, 150):
        board.send(f"SLIDER {slider}")
        time.sleep(0.8)
        paddles.append(ints(board.status()["paddles"])[0])
    check(paddles[0] < paddles[2] < paddles[1], f"slider moves the paddle: {paddles}")

    board.send("AUTO 1")
    balls, enemy, slowest = set(), set(), 0
    end = time.monotonic() + 20
    # The AI rests while the ball flies away from it, so give it a few rallies.
    while time.monotonic() < end and (len(balls) <= 30 or len(enemy) <= 5):
        status = board.status()
        balls.add(status["ball"])
        enemy.add(ints(status["paddles"])[1])
        slowest = max(slowest, int(status["work_us"]))
        time.sleep(0.05)
    shot("single")
    check(len(balls) > 30, f"ball moves ({len(balls)} positions)")
    check(len(enemy) > 5, f"AI paddle moves ({len(enemy)} positions)")
    check(slowest < 16000, f"frames fit in 16 ms (slowest seen {slowest} us)")

    board.send("BTN1")
    status = board.wait(lambda s: s["paused"] == "1", 2, "pause")
    check(True, "BTN1 pauses")
    shot("paused")
    time.sleep(1)
    check(board.status()["ball"] == status["ball"], "ball stands still")
    board.send("BTN0")
    board.wait(lambda s: s["paused"] == "0" and s["ball"] != status["ball"], 4, "resume")
    check(True, "RESUME continues the match")

    # Stay in a corner so that the match ends soon.
    board.send("AUTO 0")
    board.send("SLIDER 0")
    status = board.wait(lambda s: s["phase"] == "OVER", 180, "end of the match")
    check(max(ints(status["score"])) == 7, f"match ends at 7 points: {status['score']}")
    shot("single_over")
    board.send("SLIDER OFF")
    time.sleep(0.6)
    board.send("BTN1")
    check(on("MENU")["screen"] == "MENU", "BTN1 returns to the menu")


def coop():
    to_menu()
    board.send("RADIO SIM")
    key(300)
    check(board.status()["sel"] == "1", "slider end selects CO-OP")
    board.send("BTN0")
    on("PAIRING")
    status = board.wait(lambda s: len(s["peer_list"]) == 4, 8, "four simulated peers")
    time.sleep(1)
    status = board.status()
    levels = [r for _, r in status["peer_list"]]
    check(levels == sorted(levels, reverse=True), f"list sorted by signal: {status['peer_list']}")
    shot("pairing")

    pick("SIM-CAROL")
    board.send("BTN0")
    status = on("PAIRING", 8)
    check("SAID NO" in status["notice"], f"a refusal is reported: {status['notice']}")

    pick("SIM-ALICE")
    status = board.wait(lambda s: s["answers"] == "0,1", 8, "her YES alone")
    check(status["screen"] == "CONFIRM", "one YES does not start the match")
    shot("confirm")
    board.send("BTN0")
    status = on("GAME")
    check(status["coop"] == "1" and status["side"] == "0", "both YES: match starts, we are host")
    board.send("AUTO 1")
    time.sleep(6)
    shot("coop_host")
    status = board.wait(lambda s: s["reconnecting"] == "1", 15, "Alice's radio dropout")
    time.sleep(1)
    shot("reconnecting")
    check(board.status()["ball"] == status["ball"], "a radio dropout freezes the match")
    after = board.wait(lambda s: s["reconnecting"] == "0", 10, "reconnecting")
    check(after["screen"] == "GAME" and after["score"] == status["score"],
          f"it continues at {after['score']}")
    status = board.wait(lambda s: s["score"] != "0:0", 180, "a point")
    check(status["screen"] == "GAME", f"co-op match runs: {status['score']}")
    board.send("AUTO 0")
    leave_match()
    on("MENU")
    check(True, "EXIT in the pause menu leaves the match")

    # Now wait to be picked.
    time.sleep(0.5)
    board.send("BTN0")
    on("PAIRING")
    status = on("CONFIRM", 60)
    check(status["opponent"] == "SIM-BOB", "another player's invitation pops up")
    shot("invited")
    time.sleep(0.6)
    board.send("BTN0")
    status = on("GAME", 8)
    check(status["side"] == "1", "both YES: match starts, we are guest")
    # Bob misses nothing here: lose on purpose to see the final score arrive from the host.
    paddles = []
    for slider in (300, 0):
        board.send(f"SLIDER {slider}")
        time.sleep(0.8)
        paddles.append(ints(board.status()["paddles"])[1])
    check(paddles[0] < paddles[1], f"guest controls the rotated paddle: {paddles}")
    shot("coop_guest")
    status = board.wait(lambda s: s["paused"] == "1", 15, "Bob's pause")
    check(True, "the opponent's pause stops our match too")
    shot("coop_paused")
    time.sleep(0.5)
    board.send("BTN0")
    board.wait(lambda s: s["paused"] == "0" and s["ball"] != status["ball"], 4, "resume")
    check(True, "we can end the opponent's pause")
    status = board.wait(lambda s: s["phase"] == "OVER" or s["screen"] != "GAME", 180, "the end")
    check(status["phase"] == "OVER" and max(ints(status["score"])) == 7,
          f"guest sees the final score: {status['score']}")
    shot("coop_over")
    board.send("SLIDER OFF")
    to_menu()
    board.send("RADIO BT")
    check(board.status()["radio"] == "BT", "back on the Bluetooth radio")


try:
    single_player()
    coop()
except (TimeoutError, ValueError) as error:
    check(False, f"stopped: {error}")
finally:
    try:
        board.send("AUTO 0")
        board.send("SLIDER OFF")
    except TimeoutError:
        pass
print("ALL PASSED" if failures == 0 else f"{failures} FAILED")
sys.exit(failures != 0)
