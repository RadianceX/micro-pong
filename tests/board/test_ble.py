#!/usr/bin/env python3
# Copyright (C) 2026 RadianceX
# SPDX-License-Identifier: 0BSD
"""Real Bluetooth test: the board against this PC (pc_peer.py) in both directions, plus pause, refusal
and link loss. Needs a flashed board on the UART, a BlueZ adapter and no other board nearby.
Arguments: names of the scenarios to run (default: all)."""
import os
import re
import signal
import subprocess
import sys
import time

from board import Board

HERE = os.path.dirname(os.path.abspath(__file__))
board = Board()
failures = 0


def check(ok, what):
    global failures
    failures += not ok
    print("PASS" if ok else "FAIL", what, flush=True)


def on(screen, timeout=5.0):
    return board.wait(lambda s: s["screen"] == screen, timeout, f"screen {screen}")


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


def to_pairing():
    for _ in range(4):
        screen = board.status()["screen"]
        if screen == "MENU":
            break
        leave_match() if screen == "GAME" and board.status()["phase"] != "OVER" else board.send("BTN1")
        time.sleep(1.2)
    board.send("RADIO BT")
    board.wait(lambda s: "BLE READY" in s["ble"], 25, "Bluetooth ready")
    board.send("SLIDER 300")
    time.sleep(0.1)
    board.send("SLIDER OFF")
    board.send("BTN0")
    on("PAIRING")


def peer(*args):
    return subprocess.Popen([sys.executable, os.path.join(HERE, "pc_peer.py"), *args])


def stop(process):
    process.send_signal(signal.SIGINT)
    process.wait(5)


def play(side):
    """A few seconds of the match, then check that both directions carry data."""
    status = on("GAME", 15)
    check(status["side"] == str(side), f"match started, board is {'guest' if side else 'host'}")
    board.send("AUTO 1")
    before, start = counters(status), time.monotonic()
    time.sleep(8)
    status = board.status()
    after, span = counters(status), time.monotonic() - start
    rates = {k: round((after[k] - before[k]) / span, 1) for k in ("rx", "tx", "refused", "lost")}
    check(status["screen"] == "GAME" and rates["rx"] > 20 and rates["tx"] > 20,
          f"packets per second: {rates}, score {status['score']}")
    status = board.wait(lambda s: s["phase"] == "PLAY", 5, "ball in play")
    xs = set()
    for _ in range(20):
        xs.add(board.status()["paddles"].split(",")[1 - side])
        time.sleep(0.05)
    check(len(xs) > 2, f"the PC's paddle moves on the board ({len(xs)} positions)")
    board.send("AUTO 0")


def counters(status):
    words = dict(w.split("=") for w in status["ble"].split() if "=" in w)
    return {k: int(words[k]) for k in ("rx", "tx", "refused", "lost")}


def pc_listed():
    """BlueZ sends the PC's name only to active scanners, so the board makes one up."""
    status = board.wait(lambda s: len(s["peer_list"]) == 1, 20, "PC in the list")
    check(status["peer_list"][0][0].startswith("PONG-"), f"PC is listed: {status['peer_list']}")


def board_picks_pc():
    to_pairing()
    pc = peer("wait", "--pause", "18")
    try:
        pc_listed()
        board.send("BTN0")
        on("CONFIRM")
        board.wait(lambda s: s["answers"] == "0,1", 15, "the PC's YES")
        check(True, "the PC's YES arrives")
        board.send("BTN0")
        play(0)
        status = board.wait(lambda s: s["paused"] == "1", 15, "the PC's pause")
        check(True, "the PC pauses the board")
        time.sleep(5)
        check(board.status()["ball"] == status["ball"], "pause outlasts the 3 s timeout")
        board.send("BTN0")
        board.wait(lambda s: s["paused"] == "0" and s["ball"] != status["ball"], 4, "resume")
        check(True, "the board resumes the match")
        leave_match()
        on("MENU")
        time.sleep(1)
    finally:
        stop(pc)


def pc_picks_board():
    to_pairing()
    pc = peer("invite")
    try:
        status = on("CONFIRM", 30)
        check(status["opponent"] == "PONG-PC", f"invitation from {status['opponent']} pops up")
        time.sleep(0.6)
        board.send("BTN0")
        play(1)
        board.send("BTN1")
        time.sleep(1)
        check(board.status()["paused"] == "1", "the board pauses as guest")
        pc.kill()  # BlueZ keeps the radio link up, so only the silence tells the board
        status = on("PAIRING", 8)
        check(status["notice"] == "CONNECTION LOST", f"peer vanishes during the pause: {status['notice']}")
        board.wait(lambda s: "conn=0 " in s["ble"] and "radio=1" in s["ble"], 5, "radio back on")
        check(True, "board is visible again after the loss")
    finally:
        pc.kill()
        pc.wait()


def reconnect(pc_mode):
    """The PC cuts the link in a running match. The host dials again."""
    to_pairing()
    pc = peer(pc_mode, "--drop", "6")
    try:
        if pc_mode == "wait":
            pc_listed()
            board.send("BTN0")
        on("CONFIRM", 30)
        time.sleep(0.6)
        board.send("BTN0")
        on("GAME", 15)
        status = board.wait(lambda s: s["reconnecting"] == "1", 15, "loss of the link")
        # HCI reasons: 8 timeout, 19 closed by the PC, 22 closed by the board
        print("link lost:", [w for w in status["ble"].split() if w.startswith(("conn", "reason"))])
        start = time.monotonic()
        board.wait(lambda s: s["reconnecting"] == "0", 12, "the link")
        after = board.status()
        check(after["screen"] == "GAME" and after["score"] == status["score"],
              f"match continues at {after['score']} after {time.monotonic() - start:.1f} s")
        board.wait(lambda s: s["ball"] != status["ball"], 6, "moving ball")
        time.sleep(4)
        status = board.status()
        reason = re.search(r"reason=(\d+)", status["ble"]).group(1)
        check(status["reconnecting"] == "0", f"and keeps running (last disconnect reason {reason})")
        pc.kill()
        board.wait(lambda s: s["reconnecting"] == "1", 5, "silence")
        status = on("PAIRING", 14)
        check(status["notice"] == "CONNECTION LOST", "a peer that stays away ends the match")
    finally:
        pc.kill()
        pc.wait()


def reconnect_board_hosts():
    reconnect("wait")


def reconnect_pc_hosts():
    reconnect("invite")


def pc_refuses():
    to_pairing()
    pc = peer("wait", "--no")
    try:
        pc_listed()
        board.send("BTN0")
        on("CONFIRM")
        board.send("BTN0")
        status = on("PAIRING", 15)
        check(status["notice"] == "PONG-PC SAID NO", f"refusal: {status['notice']}")
    finally:
        stop(pc)


scenarios = {f.__name__: f for f in (board_picks_pc, pc_picks_board, pc_refuses,
                                      reconnect_board_hosts, reconnect_pc_hosts)}
for scenario in [scenarios[name] for name in sys.argv[1:]] or scenarios.values():
    print("==", scenario.__name__, flush=True)
    try:
        scenario()
    except (TimeoutError, ValueError) as error:
        check(False, f"stopped: {error}")
board.send("AUTO 0")
if board.status()["screen"] == "PAIRING":
    board.send("BTN1")
print("ALL PASSED" if failures == 0 else f"{failures} FAILED")
sys.exit(failures != 0)
