#!/usr/bin/env python3
# Copyright (C) 2026 RadianceX
# SPDX-License-Identifier: 0BSD
"""Talk to a running micro-pong board over the KitProg UART.

    board.py status                 print the STATUS lines
    board.py send "RADIO SIM" BTN1  send commands and print the answers
    board.py frame out.png          save the frame buffer
    board.py panel out.png          save what the display's own memory holds

Linux only; needs Pillow. Only one program can read the port at a time.
"""
import os
import re
import select
import sys
import termios
import time
import tty

from PIL import Image

PORT = "/dev/ttyACM0"
BAUD = termios.B460800


class Board:
    def __init__(self, port=PORT, echo=False):
        self.uart = os.open(port, os.O_RDWR | os.O_NOCTTY)
        tty.setraw(self.uart)
        attr = termios.tcgetattr(self.uart)
        attr[4] = attr[5] = BAUD
        attr[2] |= termios.CLOCAL | termios.CREAD
        termios.tcsetattr(self.uart, termios.TCSANOW, attr)
        termios.tcflush(self.uart, termios.TCIOFLUSH)
        # The probe may still deliver the end of an answer that an earlier program did not read.
        while select.select([self.uart], [], [], 0.1)[0]:
            os.read(self.uart, 65536)
        self.echo = echo
        self.buffer = b""
        self.log = []

    def _fill(self):
        if select.select([self.uart], [], [], 0.05)[0]:
            self.buffer += os.read(self.uart, 65536)

    def _write(self, data):
        os.write(self.uart, data)

    def line(self, timeout):
        """Next complete text line, or None."""
        end = time.monotonic() + timeout
        while b"\n" not in self.buffer:
            if time.monotonic() > end:
                return None
            self._fill()
        raw, self.buffer = self.buffer.split(b"\n", 1)
        text = raw.decode("ascii", "replace").strip()
        self.log.append(text)
        if self.echo and text:
            print("   |", text)
        return text

    def expect(self, prefix, timeout=3.0):
        end = time.monotonic() + timeout
        while (left := end - time.monotonic()) > 0:
            text = self.line(left)
            if text is not None and text.startswith(prefix):
                return text
        raise TimeoutError(f"no line starting with {prefix!r}; last received: {self.log[-3:]}, "
                           f"unfinished: {self.buffer[-80:]!r}")

    def send(self, command):
        self._write(command.encode() + b"\n")
        self.expect("OK " + command)

    def status(self):
        """Dict of the STATUS line, plus 'ble' (raw line) and 'peer_list' [(name, rssi)]."""
        self._write(b"STATUS\n")
        self.expect("OK STATUS")
        text = self.expect("STATUS ")
        out = dict(re.findall(r"(\w+)=('[^']*'|\S+)", text))
        out["notice"] = out["notice"].strip("'")
        out["peer_list"] = []
        while True:
            text = self.line(1.0)
            if text is None:
                raise TimeoutError("status was cut off")
            if text.startswith("PEER "):
                _, _, name, rssi = text.split()
                out["peer_list"].append((name, int(rssi)))
            elif text.startswith("BLE "):
                out["ble"] = text
                return out

    def wait(self, condition, timeout, what):
        """Poll the status until condition(status) holds."""
        end = time.monotonic() + timeout
        while True:
            status = self.status()
            if condition(status):
                return status
            if time.monotonic() > end:
                raise TimeoutError(f"{what}; last status: {status}")
            time.sleep(0.05)

    def _binary(self, length):
        end = time.monotonic() + 10
        while len(self.buffer) < length:
            if time.monotonic() > end:
                raise TimeoutError(f"dump stopped after {len(self.buffer)} of {length} bytes")
            self._fill()
        data, self.buffer = self.buffer[:length], self.buffer[length:]
        return data

    def frame(self):
        """The frame buffer as an RGB image."""
        self._write(b"FRAME\n")
        self.expect("OK FRAME")
        width, height, colors = map(int, self.expect("FRAME ").split()[1:])
        palette = self._binary(colors * 3)
        pixels = self._binary(width * height)
        self.expect("FRAME_END")
        image = Image.frombytes("P", (width, height), pixels)
        image.putpalette(palette)
        return image.convert("RGB")

    def panel(self):
        """The display controller's own memory as an RGB image."""
        self._write(b"PANEL\n")
        self.expect("OK PANEL")
        width, height = map(int, self.expect("PANEL ").split()[1:])
        pixels = self._binary(width * height * 3)
        self.expect("PANEL_END")
        return Image.frombytes("RGB", (width, height), pixels)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    command, args = sys.argv[1], sys.argv[2:]
    board = Board(echo=command in ("status", "send"))
    if command == "status":
        board.status()
    elif command == "send" and args:
        for text in args:
            board.send(text)
            time.sleep(0.1)
    elif command in ("frame", "panel") and len(args) == 1:
        getattr(board, command)().save(args[0])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
